[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Dual-Core Logging with SEGGER RTT and USART1

The **Application (App) project** provides the dual-core FreeRTOS baseline for future over-the-air (OTA) updates in [CabinetGuard](../../README.md) v0.8.0. [CM7](CM7/Core/Src/freertos.c) and [CM4](CM4/Core/Src/freertos.c) each run their own scheduler. The default task on each core logs messages periodically.

Future work will enable the application to receive update packages and confirm the new firmware version with the [Bootloader](../01_Bootloader/README.md) after a successful boot.

## Build and debug

Run [`make -C Makefile`](Makefile/Makefile) in this directory to build the firmware for both cores. Alternatively, open this directory in VS Code and press F5 to [build the firmware](.vscode/tasks.json) and [flash both cores](.vscode/launch.json) using J-Link.

> Debug the two projects separately. They currently use the same flash addresses, so flashing either project overwrites the other project's firmware.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
