[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Dual-Core USART1 Logging Template for CM7 and CM4

## Purpose

The [CabinetGuard](../../README.md) application firmware sends logs from CM7 (480 MHz) and CM4 (240 MHz) to a single serial terminal.

The [CubeMX project](STM32H757XIH6.ioc) uses STM32CubeMX 6.16.1 and STM32CubeH7 V1.12.1. See [ST application note AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf) for the dual-core architecture.

## Key Changes and Implementation Steps

This version builds on `004-dual-core-usart1-hsem-mutex` by integrating EasyLogger with the Debug module already used by standard `printf()`.

1. **Reuse the Debug module**. Each logging interface formats its own messages and passes them to [`Debug_Write()`](Common/Debug/debug.c) for transmission over [USART1](CM7/Core/Src/usart.c). The RTT option is reserved for future use.

   ```text
   printf()   → _write()           ─┐
                                    ├→ Debug_Write() → USART1
   EasyLogger → elog_port_output() ─┘
   ```

2. **Add the EasyLogger sources**. Place the source tree under `Middlewares_User/EasyLogger/` and add the source files and include paths to both Makefiles.
3. **Configure EasyLogger**. Enable logging, ANSI colors, and source locations in [elog_cfg.h](Middlewares_User/EasyLogger/inc/elog_cfg.h). Use synchronous output and leave asynchronous and buffered output disabled.
4. **Connect EasyLogger to Debug**. In [elog_port.c](Middlewares_User/EasyLogger/port/elog_port.c), `elog_port_output()` passes each complete record to the Debug module in a single call. HSEM1 prevents the two cores from interleaving their output.

   ```c
   const int written = Debug_Write(p_log, size);
   ```

   `elog_port_get_time()` uses the local core’s `HAL_GetTick()` to report elapsed time with millisecond resolution.

5. **Encapsulate logger initialization**. Add [elog_init.c](Middlewares_User/EasyLogger/init/elog_init.c) and [elog_init.h](Middlewares_User/EasyLogger/init/elog_init.h). In `Elog_Init()`, configure all log levels to include the timestamp, level, tag, file path, line number, and function name.
6. **Enable EasyLogger on both cores**. Each core calls `Debug_Init()` followed by `Elog_Init()`. CM7 releases HSEM1 between these calls so the logger can print its startup message. Define `LOG_TAG` with the core name before including `elog.h`. The two main loops log at different levels.

   **[CM7](CM7/Core/Src/main.c)**

   ```c
   log_i("System Running...");
   HAL_Delay(1000U);
   ```

   **[CM4](CM4/Core/Src/main.c)**

   ```c
   log_d("System Running...");
   HAL_Delay(500U);
   ```

## Logging constraints

Log from the main loop with interrupts enabled and the HAL tick running. The timeout is 100 ms for acquiring HSEM1 and 5 ms for each USART flag wait. The port does not retry after a timeout, so a line may be missing or incomplete.

To disable logging, set `DEBUG_LOG_ENABLE` to `0U` in [debug.h](Common/Debug/debug.h), then rebuild and flash both images.

## Build and flash

Add GNU Make and the Arm GNU Toolchain to `PATH`. Run the [top-level Makefile](Makefile/Makefile) from this directory.

```sh
make -C Makefile
```

| Core | Output basename | Flash start address |
|---|---|---|
| [CM7](Makefile/CM7/Makefile) | `Makefile/CM7/build/STM32H757XIH6_CM7` | `0x08000000` |
| [CM4](Makefile/CM4/Makefile) | `Makefile/CM4/build/STM32H757XIH6_CM4` | `0x08100000` |

Enable boot for both cores. When flashing manually, use the addresses embedded in the `.hex` files or specify the addresses above for `.bin` files. Preserve the first image when programming the second.

1. Open `03_Firmware/02_Application` in VS Code and connect a J-Link probe over SWD. On a different machine, check the tool paths in the [build tasks](.vscode/tasks.json) and [launch configuration](.vscode/launch.json).
2. Press F5 to start Cortex-Debug. The `Build All` task builds CM4 followed by CM7. A failed build [stops the debug session](.vscode/settings.json).
3. The debugger loads both `.elf` files in the same order and stops at `main` on CM7. Press F5 again to resume execution.

Both images passed a full build, and their vector table addresses match the table above. During offline checks, GDB reported a character encoding warning but resolved both breakpoints to the corresponding `main.c` files.

## Check the serial output

Connect PA9 (TX) to RX on a 3.3 V USB-to-serial adapter and connect their grounds. Set the terminal to 115200 baud, 8N1, with no flow control. Expect one `I/elog` startup message per core, then about one `I/CM7` line and two `D/CM4` lines per second in any order.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
