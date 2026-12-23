[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Makefile UART Logging Lab

## Overview

This is the dual-core application firmware for [CabinetGuard](../../README.md). CM7 sends runtime logs over USART1. In the GCC build, `_write()` in the [system calls file](CM7/Core/Src/syscalls.c) calls `__io_putchar()` once per byte. [CM4](CM4/Core/Src/main.c) participates in startup synchronization, then enters an empty loop without logging.

The [CubeMX project](STM32H757XIH6.ioc) records the pin and clock settings and uses STM32CubeMX 6.16.1 and STM32CubeH7 V1.12.1. For the dual-core architecture, see [ST application note AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf).

## Key Changes and Implementation Steps

Building on `002-cubemx-base-project`, this version adjusts the clock speeds of both cores and redirects `printf()` on CM7 to USART1.

1. **Adjust the system clock.** Switch from the external HSE clock to the internal HSI oscillator and use PLL1 to raise the CM7 clock to 480 MHz and the CM4 clock to 240 MHz.

2. **Include the standard I/O header.** Add `#include <stdio.h>` to both [`main.c`](CM7/Core/Src/main.c) and [`usart.c`](CM7/Core/Src/usart.c) on CM7.

3. **Redirect serial output.** Add the following code to `usart.c` to send `printf()` output over USART1 one byte at a time.

   ```c
   #ifdef __GNUC__
       #define PUTCHAR_PROTOTYPE int __io_putchar(int ch)
   #else
       #define PUTCHAR_PROTOTYPE int fputc(int ch, FILE *f)
   #endif

   PUTCHAR_PROTOTYPE
   {
       uint8_t data = (uint8_t)ch;

       HAL_UART_Transmit(&huart1, &data, 1, HAL_MAX_DELAY);

       return ch;
   }
   ```

4. **Test serial output.** Add the following lines to the CM7 main loop to print a status message about once a second.

   ```c
   printf("[CM7] System Running...\r\n");
   HAL_Delay(1000);
   ```

## Build the firmware

Add GNU Make and the Arm GNU Toolchain (`arm-none-eabi-`) to `PATH`. Run the [top-level Makefile](Makefile/Makefile) from this directory to build CM4 followed by CM7.

```sh
make -C Makefile
```

To build one core, run `make -C Makefile/CM4` or `make -C Makefile/CM7`. Each build produces an `.elf` for debugging, a `.hex` with programming addresses, and a `.bin` that requires an explicit start address.

| Core | Output basename | Flash start address |
|---|---|---|
| CM7 | `Makefile/CM7/build/STM32H757XIH6_CM7` | `0x08000000` |
| CM4 | `Makefile/CM4/build/STM32H757XIH6_CM4` | `0x08100000` |

A full build with GNU Make 4.4.1 and Arm GCC 15.2.1 succeeded. Both vector table addresses match the table above. During offline checks, GDB reported an encoding warning but resolved both `main` breakpoints to the correct source files in this project.

## Flash and observe the output

> **Check the CM4 target before flashing.** The [CM4 Makefile](Makefile/CM4/Makefile) defines `CORE_CM4` but passes `-mcpu=cortex-m7`. The [startup assembly](Makefile/CM4/startup_stm32h757xx_CM4.s) also specifies `.cpu cortex-m7`.

1. Confirm that both cores are enabled at boot. Connect PA9 (TX) to RX on a 3.3 V USB-to-serial adapter and connect their grounds. PA10 can stay disconnected. Set the terminal to 115200 baud, 8N1, with no flow control.
2. Open `03_Firmware/02_Application` in VS Code, install Cortex-Debug, and check the J-Link server path in [launch.json](.vscode/launch.json). The [build tasks](.vscode/tasks.json) include Build All, Build CM4, and Build CM7.
3. Press F5 to run Build All. If the build fails, [VS Code aborts the launch](.vscode/settings.json). Otherwise, the debugger loads the CM4 and CM7 ELF files in that order over J-Link/SWD and stops at `main` on CM7.
4. Press F5 again to resume. Expect one `[CM7] System Running...` line about every second. If nothing appears, check the wiring, both firmware images, and startup synchronization.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
