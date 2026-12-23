[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 CubeMX Base Project

## Project Overview

This is the dual-core application base project for [CabinetGuard](../../README.md). Both cores enter empty loops after initialization. The firmware does not print serial logs.

[STM32H757XIH6.ioc](STM32H757XIH6.ioc) uses STM32CubeMX 6.16.1 and STM32CubeH7 V1.12.1. For the dual-core architecture, see [ST application note AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf).

## Key Changes and Implementation Steps

This version adds a dual-core CubeMX project to the application firmware directory reserved in `001-project-structure`.

1. **Select the MCU.** Create a project for the `STM32H757XIH6` (TFBGA240). Keep both Cortex-M7 and Cortex-M4 enabled and select SysTick as the HAL time base for each core.

2. **Configure debugging.** Under `DEBUG`, select `Serial Wire` to reserve PA13 (SWDIO) and PA14 (SWCLK) for SWD.

3. **Configure the external clocks.** Under `RCC`, set HSE to Bypass for a 25 MHz external clock on PH0 (OSC_IN). Assign PC14 and PC15 to the LSE crystal. The startup code initializes only HSE.

4. **Set up the clock tree.** In `Clock Configuration`, select HSE directly as the SYSCLK source and leave the PLL disabled. Set the SYSCLK, AHB, and APB1–APB4 prescalers to 1 so both cores and the buses run at 25 MHz.

5. **Configure USART1.** Assign [USART1](CM7/Core/Src/usart.c) to CM7 in Asynchronous mode. Use PA9 for TX and PA10 for RX. Select 115200 baud, 8N1 (8 data bits, no parity, 1 stop bit), and no hardware flow control.

6. **Generate the project.** In `Project Manager`, name the project `STM32H757XIH6` and select `Makefile` as the toolchain. In `Code Generator`, enable separate `.c` and `.h` files for each peripheral and preserve user code on regeneration. Save the `.ioc` file and click `Generate Code`.

## Startup sequence

1. [CM4](CM4/Core/Src/main.c) enables notifications for hardware semaphore 0 (HSEM 0) and enters Stop mode.
2. [CM7](CM7/Core/Src/main.c) waits for CM4 to enter Stop mode, calls `SystemClock_Config()`, then takes and releases HSEM 0 to wake CM4.
3. CM4 clears the notification flag and calls `HAL_Init()`. Once CM7 confirms that CM4 is awake, it calls `MX_GPIO_Init()` and then `MX_USART1_UART_Init()`.

## Build and verification

Add GNU Make and the Arm GNU toolchain (`arm-none-eabi-`) to your `PATH`. Run the following command from the directory containing this README.

```bash
make -C Makefile
```

The [top-level Makefile](Makefile/Makefile) builds CM4 first, followed by CM7. Each output directory contains `.elf`, `.hex`, and `.bin` files.

| Core | Output directory | Firmware filename prefix | Flash link address |
| --- | --- | --- | --- |
| Cortex-M4 | `Makefile/CM4/build/` | `STM32H757XIH6_CM4` | `0x08100000` |
| Cortex-M7 | `Makefile/CM7/build/` | `STM32H757XIH6_CM7` | `0x08000000` |

A full build with GNU Make 4.4.1 and Arm GCC 15.2.1 succeeded. Both vector table addresses match the table above. During offline checks, GDB reported a character encoding warning but resolved both `main` breakpoints to the correct source files in this project.

## Flash and debug in VS Code

> **Check the CM4 target before flashing.** The [CM4 Makefile](Makefile/CM4/Makefile) defines `CORE_CM4` but passes `-mcpu=cortex-m7`. The [CM4 startup file](Makefile/CM4/startup_stm32h757xx_CM4.s) also declares `.cpu cortex-m7`.

Open `03_Firmware/02_Application` in VS Code, install Cortex-Debug, and check the J-Link server path in [launch.json](.vscode/launch.json). Press F5 to run [Build All](.vscode/tasks.json). If the build fails, [VS Code aborts the launch](.vscode/settings.json). Otherwise, the debugger loads the CM4 and CM7 ELF files in that order over J-Link/SWD and stops at `main` on CM7.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
