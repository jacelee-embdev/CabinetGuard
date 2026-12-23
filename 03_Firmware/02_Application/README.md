[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Dual-Core Logging with SEGGER RTT and USART1

Both [CabinetGuard](../../README.md) cores run bare-metal firmware. RTT channel 0 carries EasyLogger output. Channels 1 and 2 carry traces from CM7 and CM4 respectively.

## Key Changes and Implementation Steps

This version adds dual-core SystemView tracing to `006-dual-core-segger-rtt-integration`.

1. **Import the sources.** Download the target sources from [SEGGER’s official repository](https://github.com/SEGGERMicro/SystemView). Place the headers in `Inc` and the source files in `Src` under [Middlewares_User/SystemView](Middlewares_User/SystemView/). The new [RTT compatibility header](Middlewares_User/SEGGER_RTT/SEGGER_RTT_ConfDefaults.h) reuses the existing configuration.
2. **Share a timestamp source.** Enable TIM2 in the [CubeMX project](STM32H757XIH6.ioc) and configure it in CM7’s [tim.c](CM7/Core/Src/tim.c). Both cores read the same 10 MHz counter.
3. **Assign channels.** Set the channels and timestamp source in [SEGGER_SYSVIEW_Conf.h](Middlewares_User/SystemView/Inc/SEGGER_SYSVIEW_Conf.h). Each linker script reserves a separate trace buffer. The [MPU](CM7/BSP/MPU/bsp_mpu.c) marks the first 32 KiB of SRAM4 as non-cacheable.
4. **Initialize tracing.** Add [system_view.c](Common/SystemView/system_view.c) and [system_view.h](Common/SystemView/system_view.h). [CM7](CM7/Core/Src/main.c) starts TIM2, initializes RTT and its recorder, then releases HSEM1. [CM4](CM4/Core/Src/main.c) then initializes its recorder. Both cores call SEGGER APIs directly from SysTick and the main loop.
5. **Update the build.** The [CM4](Makefile/CM4/Makefile) and [CM7](Makefile/CM7/Makefile) Makefiles include the adapter, `SEGGER_SYSVIEW.c` and the RTT assembly file.

See the [dual-core SystemView porting guide](Docs/SystemView双核移植.md) for detailed steps and links to the source code.

## Dual-core debug output

CM7 and CM4 use the same output path. Newlib routes standard output through `_write()`, and EasyLogger sends each formatted record through [elog_port_output()](Middlewares_User/EasyLogger/port/elog_port.c#L69-L82). Both call [Debug_Write()](Common/Debug/debug.c#L234-L259).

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

`DEBUG_OUTPUT_MODE` in [debug.h](Common/Debug/debug.h) selects one output at compile time. The default is RTT channel 0. The cores use hardware semaphore HSEM1 to protect each complete write. If the lock attempt fails, the function returns immediately. Once it acquires the lock, it calls `Debug_Unlock()` even if the write fails.

CM7 and CM4 send SystemView events directly to their own RTT channels, bypassing `Debug_Write()`. You can still record both cores over RTT when logs go to USART1.

## SRAM4 debug memory layout

The [CM7 linker script](Makefile/CM7/stm32h757xx_flash_CM7.ld#L44-L47) and [CM4 linker script](Makefile/CM4/stm32h757xx_flash_CM4.ld#L43-L46) divide the first 32 KiB of SRAM4 into four regions. The diagram shows start addresses on the left and allocation sizes on the right, based on the current ELF files. `0x38008000` is the first address beyond these regions.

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

- **Use the control block address** `0x38000000` when connecting. J-Link reads the buffer addresses, capacities and read/write offsets for all three channels from the shared `_SEGGER_RTT` control block.
- **Up** carries logs and trace events from the board to the host. **Down** carries data from the host to the board, including SystemView commands to start and stop recording.
- **Alignment padding** places the next buffer on a 32-byte boundary. **Unused** marks the space left in the RTT region. **TRACE_SPARE** reserves a full 8 KiB for future use.

## Build and flash

`SYSTEM_VIEW_ENABLE` controls tracing. Use [debug.h](Common/Debug/debug.h) to disable logs or switch to [USART1](CM7/Core/Src/usart.c).

Run [`make -C Makefile`](Makefile/Makefile) here. Each core has its own `build/` directory. Open this directory in VS Code and press F5 to [build](.vscode/tasks.json) and [flash](.vscode/launch.json) both cores. Press F5 again when CM7 stops at `main()`.

## Record with SystemView

1. In [SystemView](https://www.segger.com/downloads/systemview/), press **Alt + Enter**. Select J-Link, USB, `STM32H757XI_M7`, SWD and 4000 kHz. Set **Number of cores** to 2 and the RTT control block address to `0x38000000`.
2. Click **Finish**. Press **F5** to start recording, **Shift + F5** to stop and **Ctrl + S** to save.

[![Dual-core recording. Click for the full-size image.](Docs/images/systemview-dual-core.png)](Docs/images/systemview-dual-core.png)

Zoom in on the **Timeline** with the mouse wheel. Filter the **Events List** by **Markers** to inspect `Main loop work`, which excludes the delay. **CPU Load** shows the selected core’s load, **Context** summarizes counts and execution times, and **Project** manages recorder settings.

Both cores built successfully. The hardware recording above shows 6,652 SysTick activations per core over about 6.65 seconds, or one every 1 ms.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
