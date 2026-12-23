**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 双核日志（SEGGER RTT 与 USART1）

> **[机柜卫士](../../README_zh.md) v0.7.1 已完成双核基础工程搭建。** 基于 STM32CubeMX 生成的工程，已将 `printf` 重定向到双核互斥访问的 USART1，并依次移植 EasyLogger、SEGGER RTT、SystemView 和 FreeRTOS。后续开发可直接复用任务调度、日志和追踪功能。

## 本次关键变更与实现步骤

### v0.6.0 → v0.7.0 双核 FreeRTOS 移植

从 v0.6.0（`007-dual-core-systemview-integration`）的双核裸机工程迁移到 FreeRTOS，保留 HSEM0 启动同步和共享 RTT 控制块。

1. **将 TIM2 初始化交给 CubeMX 管理**。此前的 [tim.c](CM7/Core/Src/tim.c) 和 [tim.h](CM7/Core/Inc/tim.h) 由我们手写。由于 [.ioc](STM32H757XIH6.ioc) 中已配置 TIM2，CubeMX 重新生成代码时会覆盖这两个同名文件。经核对，生成版与手写版的初始化接口和计数参数一致，因此保留生成版。TIM2 仍由 CM7 启动，双核 SystemView 继续共用 10 MHz 时间基准。
2. **保护多任务日志**。在 [elog_port.c](Middlewares_User/EasyLogger/port/elog_port.c) 中用 `xSemaphoreCreateMutex()` 为每核创建一把互斥锁。调度器启动后，EasyLogger 在格式化前获取锁，输出后释放锁，反初始化时删除锁。核间写入仍由 HSEM1 保护。
3. **分配时基**。将 HAL 时基移至各核的定时器，把 SysTick 留给 FreeRTOS。

   | 用途 | CM7 | CM4 |
   |---|---|---|
   | HAL | TIM6，1 kHz | TIM7，1 kHz |
   | FreeRTOS | SysTick，1 kHz | SysTick，1 kHz |
   | SystemView | TIM2，10 MHz | 共用 TIM2 |

4. **生成双核工程**。用 STM32CubeMX 6.16.1 和 STM32CubeH7 V1.12.1 为两核选择 `CMSIS_V2`。两核分别编译 FreeRTOS V10.3.1，各自运行调度器，用 `heap_4.c` 管理各自的 15 KiB 堆。
5. **将原有的 SystemView 裸机追踪适配到 FreeRTOS**。在 [CM7](CM7/Core/Inc/FreeRTOSConfig.h) 和 [CM4](CM4/Core/Inc/FreeRTOSConfig.h) 的 `FreeRTOSConfig.h` 中配置追踪宏并包含 `SEGGER_SYSVIEW_FreeRTOS.h`。在 [system_view.c](Common/SystemView/system_view.c) 注册 `SYSVIEW_X_OS_TraceAPI`，沿用双核 RTT 通道和 TIM2 时间戳。
6. **更新构建**。[CM7](Makefile/CM7/Makefile) 和 [CM4](Makefile/CM4/Makefile) 的 Makefile 加入内核、CMSIS-RTOS v2 适配层、HAL 时基和 `SEGGER_SYSVIEW_FreeRTOS.c`，保留原有中间件和共享内存布局。
7. **迁移周期日志**。在各核的 `freertos.c` 中定义 `LOG_TAG`，将日志移入 `defaultTask`，每个任务分配 1 KiB 栈，用 `vTaskDelay()` 延时。

   | 任务源码 | 标签 | 日志宏 | 延时 |
   |---|---|---|---|
   | [CM7](CM7/Core/Src/freertos.c) | `CM7` | `log_i()` | 1000 ms |
   | [CM4](CM4/Core/Src/freertos.c) | `CM4` | `log_d()` | 2000 ms |

8. **上板验证**。两核编译通过。经 J-Link 烧录后，已在 RTT 通道 0 观察到两个任务按上述间隔输出 `System Running...`。

### v0.7.0 → v0.7.1 SystemView 内核补丁

基于 v0.7.0（`008-dual-core-freertos-integration`）修改双核共用的 FreeRTOS V10.3.1 源码，补丁标记为 `SystemView patch`。

9. **补齐内核接口**。[FreeRTOS.h](Middlewares/Third_Party/FreeRTOS/Source/include/FreeRTOS.h) 提供默认钩子，[task.h](Middlewares/Third_Party/FreeRTOS/Source/include/task.h#L1444) 声明、[tasks.c](Middlewares/Third_Party/FreeRTOS/Source/tasks.c#L3895) 实现栈起始地址查询函数 `pxTaskGetStackStart()`。
10. **修正就绪事件**。任务进入延时、溢出延时或挂起列表时记录其离开就绪态。优先级变化时用 [prvReaddTaskToReadyList()](Middlewares/Third_Party/FreeRTOS/Source/tasks.c#L224) 重新入队，避免重复上报就绪。
11. **追踪中断**。[port.c](Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM4F/port.c#L496) 记录 SysTick 进出，与 [portmacro.h](Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM4F/portmacro.h#L93) 的 `portEND_SWITCHING_ISR()` 均在退出时记录是否请求任务切换。
12. **双核验证**。SystemView 开关两种配置均编译通过，开启后上板实测。

**SystemView** 录制约 4.86 秒，Core 0、Core 1 的 `defaultTask` 分别激活 4 次、2 次。

[![SystemView 双核时间线](Images/systemview-dual-core.png)](Images/systemview-dual-core.png)

**J-Link RTT Viewer** 显示 `I/CM7` 每秒一条，`D/CM4` 每两秒一条。

[![SEGGER RTT 双核日志](Images/rtt-dual-core.png)](Images/rtt-dual-core.png)

**开发约定**：CubeMX 生成代码使用 CMSIS-RTOS v2，手写代码使用 FreeRTOS 原生 API。

## 双核调试输出

[![HSEM1 加锁、RTT 或 USART1 写入及解锁流程](Images/debug-output-zh.svg)](Images/debug-output-zh.svg)

### 为什么用 Mutex 和 HSEM1

EasyLogger 用时间、级别和标签区分双核日志。[DEBUG_OUTPUT_MODE](Common/Debug/debug.h) 选择 RTT 通道 0（默认）或 [USART1](CM7/Core/Src/usart.c)，[SystemView](Middlewares_User/SystemView/Inc/SEGGER_SYSVIEW_Conf.h) 使用通道 1、2。

- **核内任务互斥**。调度器启动后，[elog_output()](Middlewares_User/EasyLogger/src/elog.c#L592) 在格式化前[获取本核 Mutex](Middlewares_User/EasyLogger/port/elog_port.c#L122)，输出返回后[释放](Middlewares_User/EasyLogger/port/elog_port.c#L149)。其他任务阻塞等待，避免改写同一 `log_buf`。HSEM1 快速获取时进程号固定为 0，无法区分同核任务。
- **核间输出互斥**。两核的 Mutex 彼此独立。[elog_port_output()](Middlewares_User/EasyLogger/port/elog_port.c#L103) 和 `_write()` 都调用 [Debug_Write()](Common/Debug/debug.c#L234)。它取得 HSEM1 后才写入共享通道，写入成功或失败都[释放 HSEM1](Common/Debug/debug.c#L192)。`printf` 绕过 EasyLogger 的锁，HSEM1 只保护一次写入。

### 为什么不关中断或进入临界区

两者都无法阻止另一核写入，还会延迟本核中断响应。关全局中断设置 `PRIMASK`，FreeRTOS 临界区通过 `BASEPRI` 屏蔽优先级数值 5–15 的中断，都会挡住优先级 15 的 TIM6 或 TIM7。此时 `HAL_GetTick()` 停止递增，若持续拿不到 HSEM1，软件设定的 100 ms 超时就无法生效。

[Debug_Lock()](Common/Debug/debug.c#L167) 检测到 `IPSR`、`PRIMASK`、`BASEPRI` 或 `FAULTMASK` 非零时直接返回 `-1`，跳过 HSEM1 轮询。正常轮询满 100 ms 仍未取得锁也返回 `-1`。两种情况都丢弃日志，不补发。IRQ 中不能等待 Mutex，应通知任务打印。

## SRAM4 调试内存布局

[CM7](Makefile/CM7/stm32h757xx_flash_CM7.ld#L44-L47) 和 [CM4](Makefile/CM4/stm32h757xx_flash_CM4.ld#L43-L46) 的链接脚本将 SRAM4 前 32 KiB 分成四区，[MPU](CM7/BSP/MPU/bsp_mpu.c) 禁用该区域的缓存。

[![SRAM4 分区](Images/sram4-debug-layout-zh.svg)](Images/sram4-debug-layout-zh.svg)

连接 J-Link 时填写三通道共用的 **RTT 控制块地址 `0x38000000`**。上行传输日志和事件，下行传输命令。对齐填充保证缓冲区按 32 字节对齐。

## 构建和烧录

在本目录运行 [`make -C Makefile`](Makefile/Makefile)，产物位于各核的 `build/`。用 VS Code 打开本目录，按 F5 依次[构建](.vscode/tasks.json) CM4、CM7 并[烧录两核](.vscode/launch.json)。停在 CM7 的 `main()` 后再按 F5 运行。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
