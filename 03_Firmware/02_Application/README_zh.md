**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 双核日志（SEGGER RTT 与 USART1）

[机柜卫士](../../README_zh.md)采用双核裸机架构。RTT 通道 0 输出 EasyLogger 日志，通道 1、2 分别追踪 CM7、CM4。

## 本次关键变更与实现步骤

在 `006-dual-core-segger-rtt-integration` 基础上增加 SystemView 双核追踪。

1. **导入源码**。从 [SEGGER 官方仓库](https://github.com/SEGGERMicro/SystemView) 下载源码，将头文件和源文件分别放入 [SystemView](Middlewares_User/SystemView/) 的 `Inc` 和 `Src`，用[兼容头](Middlewares_User/SEGGER_RTT/SEGGER_RTT_ConfDefaults.h)复用 RTT 配置。
2. **统一时间戳**。在 [CubeMX](STM32H757XIH6.ioc) 启用 TIM2，[CM7](CM7/Core/Src/tim.c) 配置 10 MHz 计数器供两核读取。
3. **分配通道**。在[配置头文件](Middlewares_User/SystemView/Inc/SEGGER_SYSVIEW_Conf.h)中指定通道和时间戳。两核链接脚本分别预留缓冲区，[MPU](CM7/BSP/MPU/bsp_mpu.c) 将 SRAM4 前 32 KiB 设为不可缓存。
4. **接入追踪**。新增 [system_view.c](Common/SystemView/system_view.c) 和 [system_view.h](Common/SystemView/system_view.h)。[CM7](CM7/Core/Src/main.c) 启动 TIM2，初始化 RTT 和本核追踪后释放 HSEM1，[CM4](CM4/Core/Src/main.c) 再初始化追踪。两核在 SysTick 和主循环直接调用官方 API。
5. **更新构建**。[CM4](Makefile/CM4/Makefile) 和 [CM7](Makefile/CM7/Makefile) 的 Makefile 编译适配层、`SEGGER_SYSVIEW.c` 和 RTT 汇编。

详细步骤和源码位置见 [SystemView 双核移植](Docs/SystemView双核移植.md)。

## 双核调试输出架构

CM7 和 CM4 共用一套输出逻辑。标准库通过 `_write()` 重定向输出，EasyLogger 通过 [elog_port_output()](Middlewares_User/EasyLogger/port/elog_port.c#L69-L82) 提交整条日志。两条路径都进入 [Debug_Write()](Common/Debug/debug.c#L234-L259)。

```text
       printf() / puts()                   log_i() / log_d()
               ↓                                   ↓
        Newlib (stdout)                      elog_output()
               ↓                                   ↓
           _write()                       elog_port_output()
               └─────────────────┬─────────────────┘
                                 ↓
                           Debug_Write()
                                 ↓
                           Debug_Lock()   → HAL_HSEM_FastTake(1)
                                 ↓
                         DEBUG_OUTPUT_MODE
               ┌─────────────────┴─────────────────┐
               ↓                                   ↓
       Debug_UartWrite()                   Debug_RttWrite()
               ↓                                   ↓
          USART1->TDR                  SEGGER_RTT_Write(0, ...)
               └─────────────────┬─────────────────┘
                                 ↓
                          Debug_Unlock()  → HAL_HSEM_Release(1, 0)
```

[debug.h](Common/Debug/debug.h) 中的 `DEBUG_OUTPUT_MODE` 在编译时二选一，默认走 RTT 通道 0。两核用硬件信号量 HSEM1 互斥，保护一次完整的写入。拿锁失败就返回；拿锁成功后，无论写入成功还是失败，都会执行 `Debug_Unlock()`。

SystemView 事件由 CM7、CM4 分别写入自己的 RTT 通道，不经过 `Debug_Write()`。因此即使日志切到 USART1，仍可通过 RTT 录制双核事件。

## SRAM4 调试内存布局

[CM7 链接脚本](Makefile/CM7/stm32h757xx_flash_CM7.ld#L44-L47)和 [CM4 链接脚本](Makefile/CM4/stm32h757xx_flash_CM4.ld#L43-L46)将 SRAM4 的前 32 KiB 划为四个区。图中左侧是当前两核 ELF 中各块的起始地址，右侧是分配大小。`0x38008000` 是这段区域之后的第一个地址。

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

`SYSTEM_VIEW_ENABLE` 控制追踪。[debug.h](Common/Debug/debug.h) 可关闭日志或切换到 [USART1](CM7/Core/Src/usart.c)。

在本目录运行 [`make -C Makefile`](Makefile/Makefile)，产物位于各核的 `build/`。用 VS Code 打开本目录，按 F5 [构建](.vscode/tasks.json)并[烧录](.vscode/launch.json)两核，停在 CM7 的 `main()` 后再按 F5 运行。

## 用 SystemView 录制

1. 在 [SystemView](https://www.segger.com/downloads/systemview/) 按 **Alt + Enter**，选 J-Link、USB、`STM32H757XI_M7`、SWD、4000 kHz。核心数填 2，RTT 地址填 `0x38000000`。
2. 点击 **Finish**，按 **F5** 开始，**Shift + F5** 停止，**Ctrl + S** 保存。

[![双核实测，点击查看原图](Docs/images/systemview-dual-core.png)](Docs/images/systemview-dual-core.png)

用滚轮放大 **Timeline**，在 **Events List** 筛选 **Markers** 查看 `Main loop work` 耗时（不含延时）。**CPU Load** 显示单核负载，**Context** 汇总次数和耗时，**Project** 管理录制配置。

两核编译通过。实测 6.65 秒，每核记录 6652 次 SysTick，周期约 1 ms。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
