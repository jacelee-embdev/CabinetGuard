**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 双核日志（SEGGER RTT 与 USART1）

[机柜卫士](../../README_zh.md) v0.7.0 在 CM7 和 CM4 上分别运行 FreeRTOS。用 J-Link 连接 RTT 通道 0，可按标签区分两核的日志。

## 本次关键变更与实现步骤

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

**开发约定**：CubeMX 生成代码使用 CMSIS-RTOS v2，手写代码使用 FreeRTOS 原生 API。

## 双核调试输出

`printf()` 经 `_write()`、EasyLogger 经 [elog_port_output()](Middlewares_User/EasyLogger/port/elog_port.c#L103) 调用 [Debug_Write()](Common/Debug/debug.c#L234)。等待 HSEM1 超过 100 ms 时丢弃该条日志。

```text
  printf() / puts()                log_i() / log_d()
         |                                 |
      _write()                  elog_output()  [本核 Mutex]
         |                                 |
         |                         elog_port_output()
         +-----------------+---------------+
                           |
                     Debug_Write()  [HSEM1]
                           |
                  +--------+--------+
                  |                 |
              RTT 通道 0           USART1
```

在 [debug.h](Common/Debug/debug.h) 中用 `DEBUG_OUTPUT_MODE` 将默认的 RTT 输出切换至 [USART1](CM7/Core/Src/usart.c)。[SystemView 通道](Middlewares_User/SystemView/Inc/SEGGER_SYSVIEW_Conf.h)独立于日志输出。

## SRAM4 调试内存布局

[CM7](Makefile/CM7/stm32h757xx_flash_CM7.ld#L44-L47) 和 [CM4](Makefile/CM4/stm32h757xx_flash_CM4.ld#L43-L46) 的链接脚本将 SRAM4 前 32 KiB 分成四区，[MPU](CM7/BSP/MPU/bsp_mpu.c) 禁用该区域的缓存。

```text
           ┌─ RTT_RAM  ·  CM7 + CM4 ─────────────── 8 KiB ─┐
0x38000000 │  RTT control block  (_SEGGER_RTT)      168 B  │
0x380000A8 │  Alignment padding                      24 B  │
0x380000C0 │  CH0 Down                               16 B  │
0x380000D0 │  Alignment padding                      16 B  │
0x380000E0 │  CH0 Up  ·  printf / EasyLogger       4096 B  │
0x380010E0 │  Unused                               3872 B  │
           ├─ SYSVIEW_CM7  ·  SystemView ────────── 8 KiB ─┤
0x38002000 │  CH1 Down  ·  CM7 commands               8 B  │
0x38002008 │  Alignment padding                      24 B  │
0x38002020 │  CH1 Up  ·  CM7 events                8160 B  │
           ├─ SYSVIEW_CM4  ·  SystemView ────────── 8 KiB ─┤
0x38004000 │  CH2 Down  ·  CM4 commands               8 B  │
0x38004008 │  Alignment padding                      24 B  │
0x38004020 │  CH2 Up  ·  CM4 events                8160 B  │
           ├─ TRACE_SPARE ───────────────────────── 8 KiB ─┤
0x38006000 │  Reserved                             8192 B  │
0x38008000 └───────────────────────────────────────────────┘
```

- **连接时填控制块地址** `0x38000000`。J-Link 从 `_SEGGER_RTT` 中读取各通道的缓冲区地址、容量和读写位置。三个通道共用这一个控制块。
- **Up** 表示开发板发往电脑，传输日志或追踪事件。**Down** 表示电脑发往开发板，例如 SystemView 的开始和停止录制命令。
- **Alignment padding** 是为下一个缓冲区起点对齐到 32 字节边界而留出的空间。**Unused** 是 RTT 分区的剩余空间，**TRACE_SPARE** 是完整预留的 8 KiB。

## 构建和烧录

在本目录运行 [`make -C Makefile`](Makefile/Makefile)，产物位于各核的 `build/`。用 VS Code 打开本目录，按 F5 依次[构建](.vscode/tasks.json) CM4、CM7 并[烧录两核](.vscode/launch.json)。停在 CM7 的 `main()` 后再按 F5 运行。

## 用 SystemView 录制

在 [system_view.h](Common/SystemView/system_view.h) 启用 `SYSTEM_VIEW_ENABLE`。在 [SystemView](https://www.segger.com/downloads/systemview/) 按 **Alt + Enter**，选 J-Link、USB、`STM32H757XI_M7`、SWD、4000 kHz。核心数填 2，RTT 控制块地址填 `0x38000000`。点击 **Finish**，按 **F5** 开始，**Shift + F5** 停止，**Ctrl + S** 保存。

**追踪限制**：v0.7.0 已接入任务追踪接口，尚未修改内核。计划在 v0.7.1 补充任务状态和中断追踪钩子，再验证完整时间线。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
