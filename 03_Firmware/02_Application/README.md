[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Dual-Core Logging with SEGGER RTT and USART1

The [CabinetGuard](../../README.md) application firmware uses EasyLogger on CM7 and CM4. Both cores route `printf()` through the same output channel as EasyLogger. A J-Link probe connected over SWD can read RTT logs from both cores.

The [project configuration](STM32H757XIH6.ioc) uses STM32CubeMX 6.16.1 and STM32CubeH7 V1.12.1. See [ST AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf) for the dual-core architecture.

## Log output paths

```text
       printf()                     log_i() / log_d()
          ↓                                 ↓
       _write()                     elog_port_output()
          └────────────────┬────────────────┘
                           ↓
                      Debug_Write()
                           ↓
                   Debug_Lock()  [HSEM1]
          ┌────────────────┴────────────────┐
          ↓                                 ↓
   Debug_RttWrite()                  Debug_UartWrite()
          ↓                                 ↓
SEGGER_RTT_Write(0, …)                   USART1
          └────────────────┬────────────────┘
                           ↓
                     Debug_Unlock()
```

HSEM1 protects one call to `Debug_Write()` at a time. [EasyLogger](Middlewares_User/EasyLogger/port/elog_port.c) submits each record in one call. A single `printf()` can issue multiple writes.

## Key Changes and Implementation Steps

Building on `005-dual-core-easylogger-integration`, this version adds SEGGER RTT as the default output and keeps USART1 as an option.

1. **Add the RTT source.** The [CM7](Makefile/CM7/Makefile) and [CM4](Makefile/CM4/Makefile) Makefiles add the RTT include path and compile only `SEGGER_RTT.c` from the package. The existing logging code still formats the messages.
2. **Configure the control block and buffers.** In [SEGGER_RTT_Conf.h](Middlewares_User/SEGGER_RTT/SEGGER_RTT_Conf.h), channel 0 uses a 4096-byte up buffer and a 16-byte down buffer. In non-blocking skip mode, RTT skips the entire write if the up buffer lacks space.
3. **Map shared memory.** The [CM7](Makefile/CM7/stm32h757xx_flash_CM7.ld) and [CM4](Makefile/CM4/stm32h757xx_flash_CM4.ld) linker scripts reserve 8 KiB of SRAM4 at `0x38000000`. They place `.rtt_cb` and `.rtt_buffer` on 32-byte boundaries in `.rtt_shared (NOLOAD)`, outside the ranges cleared at startup. Both cores share the read and write indices.
4. **Configure the CM7 MPU.** After `MPU_Config()`, CM7 calls [MPU_ConfigRttRegion()](CM7/BSP/MPU/bsp_mpu.c) to mark region 1 as shareable, non-cacheable, and execute-never. The data cache remains disabled.
5. **Initialize RTT once.** Only CM7 calls `SEGGER_RTT_Init()` in [Debug_Init()](Common/Debug/debug.c). It releases HSEM1 after initialization. CM4 must acquire HSEM1 before writing.
6. **Extend the Debug output interface.** Based on `DEBUG_OUTPUT_MODE`, `Debug_Write()` selects the new `Debug_RttWrite()` or the existing `Debug_UartWrite()`. Callers need no changes.

## Build and flash

In [debug.h](Common/Debug/debug.h), set `DEBUG_OUTPUT_MODE` to `DEBUG_OUTPUT_RTT` (default) or `DEBUG_OUTPUT_UART`. Set `DEBUG_LOG_ENABLE` to `0U` to disable logging. Use the same settings on both cores, then rebuild and flash both images after any change.

Add GNU Make and the Arm GNU Toolchain to `PATH`. Run the [top-level Makefile](Makefile/Makefile) from this directory.

```sh
make -C Makefile
```

| Core | Output path without .elf, .hex, or .bin | Flash start address |
|---|---|---|
| [CM7](CM7/Core/Src/main.c) | `Makefile/CM7/build/STM32H757XIH6_CM7` | `0x08000000` |
| [CM4](CM4/Core/Src/main.c) | `Makefile/CM4/build/STM32H757XIH6_CM4` | `0x08100000` |

Open `03_Firmware/02_Application` in VS Code and check the tool paths in the [build tasks](.vscode/tasks.json) and [launch configuration](.vscode/launch.json). Press F5 to run `Build All`, which builds CM4 followed by CM7. After a successful build, Cortex-Debug loads both ELF files via J-Link/SWD and stops at `main()` on CM7. Press F5 again to resume.

## View logs

- **RTT.** During debugging, select `Existing Session` in RTT Viewer, set the control block address to `0x38000000`, and open channel 0. For a standalone connection, end the debug session first, then select `STM32H757XI_M7`, SWD, and 4000 kHz. See the [RTT porting notes](Docs/06_SEGGER_RTT移植.md) for color output.
- **[USART1](CM7/Core/Src/usart.c).** Connect PA9 (TX) to RX on a 3.3 V USB-to-serial adapter and connect their grounds. Set the terminal to 115200 baud, 8N1, with no flow control.

Log from the main loop with interrupts enabled and the HAL tick running. The timeout is 100 ms for acquiring HSEM1 and 5 ms for each USART flag. A transmit timeout can leave a partial record.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
