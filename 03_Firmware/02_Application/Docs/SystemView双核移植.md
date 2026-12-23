# STM32H757XIH6 双核移植 SystemView

两核分别编译同一份 [SystemView 适配层](../Common/SystemView/system_view.c) 和 SEGGER_SYSVIEW.c。当前记录裸机 SysTick 和主循环工作区间，未接入 FreeRTOS。录制由上位机发起，未连接主机时固件照常运行。

## 移植步骤与源码位置

以下路径均相对于 `03_Firmware/02_Application`。本工程已包含移植文件，直接构建时可跳过下载。

1. **导入目标端源码**。从 [SEGGER 官方仓库](https://github.com/SEGGERMicro/SystemView) 下载源码。在 [SystemView/Inc](../Middlewares_User/SystemView/Inc/) 放入 `Global.h`、`SEGGER.h`、`SEGGER_SYSVIEW.h`、`SEGGER_SYSVIEW_Int.h`、`SEGGER_SYSVIEW_Conf.h` 和 `SEGGER_SYSVIEW_ConfDefaults.h`，在 [SystemView/Src](../Middlewares_User/SystemView/Src/) 放入 `SEGGER_SYSVIEW.c`。目录中的 FreeRTOS 适配文件留作参考，当前不参与构建。
2. **复用 RTT**。新增 [SEGGER_RTT_ConfDefaults.h](../Middlewares_User/SEGGER_RTT/SEGGER_RTT_ConfDefaults.h)，转引现有的 `SEGGER_RTT_Conf.h`。在 [SEGGER_SYSVIEW_Conf.h](../Middlewares_User/SystemView/Inc/SEGGER_SYSVIEW_Conf.h#L42-L65) 按 `CORE_CM7` 和 `CORE_CM4` 选择通道、内核名和 ID 基址，指定 `TIM2->CNT` 为时间戳来源。
3. **配置公共时钟**。在 [CubeMX 工程](../STM32H757XIH6.ioc) 中为 CM7 启用 TIM2，并在 [HAL 配置](../CM7/Core/Inc/stm32h7xx_hal_conf.h#L77) 启用定时器模块。新增 [tim.h](../CM7/Core/Inc/tim.h) 和 [tim.c](../CM7/Core/Src/tim.c#L47)，由 `MX_TIM2_Init()` 配置计数器。外设共享机制见 [ST AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf)。
4. **划分内存**。修改 [CM7 链接脚本](../Makefile/CM7/stm32h757xx_flash_CM7.ld) 和 [CM4 链接脚本](../Makefile/CM4/stm32h757xx_flash_CM4.ld)，将 `.sysview_buffer` 分别映射到各核的 `.sysview` 段。[bsp_mpu.c](../CM7/BSP/MPU/bsp_mpu.c#L53) 保留原基址，将 Region 1 从 8 KiB 扩至 32 KiB。
5. **接入启动流程**。新增 [system_view.h](../Common/SystemView/system_view.h) 和 [system_view.c](../Common/SystemView/system_view.c#L63-L125)，在 `SystemView_Init()` 中注册本核通道、系统描述及标记名。把 `SEGGER_RTT_Init()` 从 [Debug_Init()](../Common/Debug/debug.c) 移至 [CM7 main()](../CM7/Core/Src/main.c#L165-L193)，让日志关闭时也能录制。[CM4 main()](../CM4/Core/Src/main.c#L119-L128) 在日志初始化前调用 `SystemView_Init()`。
6. **添加事件**。在 [CM7](../CM7/Core/Src/stm32h7xx_it.c#L186-L206) 和 [CM4](../CM4/Core/Src/stm32h7xx_it.c#L186-L206) 的 `SysTick_Handler()` 中记录中断进入与退出。在 [CM7 主循环](../CM7/Core/Src/main.c#L214-L223) 和 [CM4 主循环](../CM4/Core/Src/main.c#L146-L155) 中用标记包住日志调用。
7. **更新编译清单**。在 [CM7 Makefile](../Makefile/CM7/Makefile) 和 [CM4 Makefile](../Makefile/CM4/Makefile) 中添加 `Common/SystemView` 和 `Middlewares_User/SystemView/Inc` 头文件路径，编译 `system_view.c`、`SEGGER_SYSVIEW.c` 及现有的 `SEGGER_RTT_ASM_ARMv7M.S`。仅 CM7 编译 `tim.c`。

## 开关与构建

在 [system_view.h](../Common/SystemView/system_view.h) 设置 `SYSTEM_VIEW_ENABLE`，默认值为 `1U`。日志仍由 [debug.h](../Common/Debug/debug.h) 的 `DEBUG_LOG_ENABLE` 和 `DEBUG_OUTPUT_MODE` 控制。关闭日志或改用 USART1 时，SystemView 仍可使用 RTT。

两核应使用相同配置。在 `03_Firmware/02_Application` 运行 `make -C Makefile`，将两个 ELF 一起下载到目标板。

## 启动与时间戳

1. CM7 先配置 MPU Region 1，获取 HSEM1，再通过 HSEM0 唤醒 CM4。
2. CM7 启动 TIM2。计数频率为 240 MHz ÷ (23 + 1) = 10 MHz，自动重载值为 `0xFFFFFFFF`，无需定时器中断。
3. 只要有一个客户端使用 RTT，CM7 就在 main 中初始化一次共享控制块。开启追踪时，CM7 注册 CH1 后再释放 HSEM1。
4. CM4 通过 HSEM1 等待共享资源就绪，超时为 100 ms。随后请求 C2 的 TIM2 时钟，注册 CH2。两核读取同一个 `TIM2->CNT`。各自的 SysTick、HAL 时基和 EasyLogger 时间接口保持原样。

## SRAM4 分区

CM7 的 MPU Region 1 从 `0x38000000` 起覆盖 32 KiB，属性为可共享、不可缓存、不可缓冲、不可执行。两个 Flash 链接脚本都将 RTT 和追踪缓冲区放在 32 字节对齐的 NOLOAD 段中。

| 起始地址 | 预留空间 | 用途 |
|---|---:|---|
| `0x38000000` | 8 KiB | 共享 RTT 控制块与 CH0 日志 |
| `0x38002000` | 8 KiB | CM7 的 CH1 |
| `0x38004000` | 8 KiB | CM4 的 CH2 |
| `0x38006000` | 8 KiB | 预留 |

每个追踪分区包含 8160 字节上行缓冲、8 字节下行缓冲和 24 字节对齐空间。HSEM1 仅用于启动同步和共享日志写入，追踪事件独立写入本核通道。

## 记录事件

每个内核只需调用一次 `SystemView_Init()`。初始化成功后，直接调用 `SEGGER_SYSVIEW.h` 中的官方 API。主循环使用标记 ID 1。测量其他代码段时，选择另一个 ID，起止使用相同的值。

```c
#if SYSTEM_VIEW_ENABLE
    SEGGER_SYSVIEW_MarkStart(2U);
#endif  /* SYSTEM_VIEW_ENABLE */

    Sensor_ReadData();

#if SYSTEM_VIEW_ENABLE
    SEGGER_SYSVIEW_MarkStop(2U);
#endif  /* SYSTEM_VIEW_ENABLE */
```

SysTick 在初始化完成前就可能触发。两核的中断入口各自读取一次本核的 `g_system_view_ready`，用同一个值决定是否调用 `SEGGER_SYSVIEW_RecordEnterISR()` 和 `SEGGER_SYSVIEW_RecordExitISR()`。无论追踪是否开启，`HAL_IncTick()` 都照常执行。

## 上板验收

1. 两核均运行后，打开 SystemView 的 Target → Recorder Configuration。选择 J-Link、STM32H757XI_M7、SWD，设置 Number of cores 为 2，RTT 控制块地址为 `0x38000000`。
2. 按 F5 开始录制，开启 View → Synchronize Cores。检查两个核心的 SysTick 事件，正常运行时每核约 1 ms 一次。
3. 检查 `Main loop work` 标记。CM7 约每 1 s 出现一次，CM4 约每 500 ms 出现一次。标记覆盖主循环中的日志调用，不含 HAL_Delay。停录后再启动一次，确认两路都能重新响应。
4. 在 RTT 日志模式下检查 CH0 的两核输出。若只出现一个核心，先检查两核是否烧录了同一配置，再核对两个 map 中的 `.rtt_shared` 和 `.sysview` 地址。

## 本次录制

[SystemView V4.10b 实测原图](images/systemview-dual-core.png)右下角显示共录制 6.651996 秒、26,662 个事件。底部 Context 中两个 SysTick 的 Activations 均为 6,652，符合每核约 1 ms 一次的预期。两行 CPU Load 分别为 0.14% 和 0.11%，只代表各核的 SysTick 占用。裸机主循环中的忙等待也可能显示为 Idle。

移植依据见 [SEGGER 多核录制说明](https://kb.segger.com/How_to_use_SystemView_Multicore) 和 [SystemView 用户手册](https://doc.segger.com/UM08027_SystemView.html)。
