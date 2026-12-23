[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Dual-Core USART1 Logging Template for CM7 and CM4

## Purpose

The [CabinetGuard](../../README.md) application firmware sends logs from both cores to a single serial terminal.

The [CubeMX project](STM32H757XIH6.ioc) uses STM32CubeMX 6.16.1 and STM32CubeH7 V1.12.1. CM7 runs at 480 MHz and CM4 at 240 MHz. See [ST application note AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf) for the dual-core architecture.

## Key Changes and Implementation Steps

This version extends the CM7 logging in `003-cm7-usart1-printf-redirection` to CM4. Both cores use hardware semaphore HSEM1 to share USART1.

1. **Add the Debug module**. Create [debug.c](Common/Debug/debug.c) and [debug.h](Common/Debug/debug.h) under `Common/Debug/`. Add the source file and include path to both Makefiles.
2. **Protect USART1 initialization**. CM7 takes HSEM1 before waking CM4 through HSEM0. It releases HSEM1 after initializing [USART1](CM7/Core/Src/usart.c) and calling `Debug_Init()`, so CM4 cannot transmit too early.
3. **Enable the USART1 clock on CM4**. CM4 calls `__HAL_RCC_C2_USART1_CLK_ENABLE()` in `Debug_Init()`. CM7 still configures the GPIO pins and serial parameters.
4. **Share the transmit function**. Remove the CM7 implementation of `__io_putchar()` and override `_write()` in the shared module. It calls `Debug_Write()` to take HSEM1, write each byte to `USART1->TDR`, and release HSEM1 once transmission completes (`TC` is set).
5. **Test output from both cores**. Each main loop prints its own prefix at a different interval. These excerpts omit the logging switch and error handling.

   **[CM7](CM7/Core/Src/main.c)**

   ```c
   printf("[CM7] System Running...\r\n");
   HAL_Delay(1000U);
   ```

   **[CM4](CM4/Core/Src/main.c)**

   ```c
   printf("[CM4] System Running...\r\n");
   HAL_Delay(500U);
   ```

## Logging guidelines

- Each core uses a 128-byte line buffer for `stdout`. HSEM1 protects one `Debug_Write()` call. A single `printf()` may issue multiple writes. To prevent interleaving, format the entire message first and pass it to `Debug_Write()` in one call.
- Keep interrupts enabled and the HAL tick running while logging. The timeout is 100 ms for acquiring HSEM1 and 5 ms for each USART flag wait. A transmit timeout may leave a partial line.
- To disable logging, set `DEBUG_LOG_ENABLE` to `0U` in `debug.h`, then rebuild and flash both images.

## Build and flash

The CM4 compiler options and startup file now target `cortex-m4`. Add GNU Make and the Arm GNU Toolchain to `PATH`. Run the [top-level Makefile](Makefile/Makefile) from this directory to build both images.

```sh
make -C Makefile
```

| Core | Output basename | Flash start address |
|---|---|---|
| [CM7](Makefile/CM7/Makefile) | `Makefile/CM7/build/STM32H757XIH6_CM7` | `0x08000000` |
| [CM4](Makefile/CM4/Makefile) | `Makefile/CM4/build/STM32H757XIH6_CM4` | `0x08100000` |

Enable boot for both cores. When flashing manually, preserve the other core’s image. Each `.hex` file includes its address. For `.bin` files, use the addresses above.

1. Open `03_Firmware/02_Application` in VS Code and connect a J-Link probe over SWD. On a different machine, check the tool paths in the [build tasks](.vscode/tasks.json) and [launch configuration](.vscode/launch.json).
2. Press F5 to start Cortex-Debug. The `Build All` task builds CM4 followed by CM7. A failed build [aborts the debug session](.vscode/settings.json) to avoid flashing stale images.
3. The debugger loads the CM4 and CM7 `.elf` files in that order and stops at `main` on CM7. Press F5 again to resume execution.

A full build with GNU Make 4.4.1 and Arm GCC 15.2.1 succeeded. Both vector table addresses match the table above. Offline GDB checks resolved each breakpoint to the corresponding `main.c` file.

## Check the serial output

Connect PA9 (TX) to RX on a 3.3 V USB-to-serial adapter and connect their grounds. PA10 can stay disconnected. Set the terminal to 115200 baud, 8N1, with no flow control. Expect about one `[CM7]` line and two `[CM4]` lines per second, in any order.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
