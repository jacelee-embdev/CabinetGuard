**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

> **Version 0.7.1 completes the [dual-core firmware foundation](03_Firmware/02_Application/README.md) and development environment.** Starting with an STM32CubeMX project, we redirected `printf` to USART1, serialized access from both cores and integrated EasyLogger, SEGGER RTT, SystemView and FreeRTOS. Sensor, display and alarm tasks can now use the existing scheduling, logging and tracing facilities.

CabinetGuard is an environmental monitor for a single equipment cabinet, designed for the dual-core STM32H757 microcontroller. The first milestone is to monitor temperature, humidity, and water leaks continuously without a computer or network connection. The touchscreen will distinguish environmental alarms from sensor faults.

Later work will focus on recording when alarms start and clear and exporting logs over Ethernet so technicians can investigate events between inspections. Over-the-air (OTA) firmware updates depend on whether the site allows access to a maintenance network and scheduled downtime.

## Project layout

```text
CabinetGuard/
├── 01_Project_Management/              # Project management
│   ├── 01_需求分析/                    # Requirements analysis
│   ├── 02_功能定义与功能图谱/          # Feature definition and mapping
│   ├── 03_技术方案分析与制定/          # Technical design
│   ├── 04_硬件选型/                    # Hardware selection
│   ├── 05_设计风险分析/                # Design risk assessment
│   └── 06_开发计划与测试规划/          # Development and test planning
├── 02_Reference/                       # Hardware references
│   ├── 01_MCU/                         # Microcontroller
│   ├── 02_Development_Board/           # Development board and onboard peripherals
│   ├── 03_SDRAM/                       # External RAM
│   ├── 04_SD_NAND/                     # Log storage
│   ├── 05_W5500/                       # Ethernet module
│   ├── 06_LCD_Touch/                   # LCD and touch input
│   ├── 07_Temperature_Humidity/        # Temperature and humidity sensor
│   ├── 08_Water_Leak/                  # Water leak sensor
│   ├── 09_EEPROM/                      # Nonvolatile storage
│   └── 10_RS485/                       # RS485 communication module
├── 03_Firmware/                        # Embedded firmware
│   ├── 01_Bootloader/                  # Bootloader
│   └── 02_Application/                 # Dual-core FreeRTOS, logging and SystemView tracing
└── 04_Tools/                           # Host applications and utilities
```

## Current status

The [STM32H757XIH6 application firmware v0.7.1](03_Firmware/02_Application/README.md) runs independent FreeRTOS V10.3.1 instances on CM7 (480 MHz) and CM4 (240 MHz). The cores synchronize at startup. Each core protects EasyLogger with its own mutex, and a hardware semaphore coordinates writes between cores. See the [dual-core debug output diagram](03_Firmware/02_Application/README.md#dual-core-debug-output).

Periodic logging has been verified on the development board. Connect a J-Link probe to SEGGER RTT channel 0 to see an info message from CM7 every second and a debug message from CM4 every two seconds. You can select USART1 at compile time.

The FreeRTOS kernel now includes task state and interrupt trace hooks. We verified [dual-core SystemView recording](03_Firmware/02_Application/README.md#key-changes-and-implementation-steps) on the development board.

Run `make -C Makefile` from `03_Firmware/02_Application/` to build both images. Open that directory in VS Code and press F5 to build CM4 followed by CM7, flash both images via J-Link, and debug CM7.

The [project management folder](01_Project_Management/) contains six documents covering requirements, features, technical design, hardware selection, risks, and test planning. Sensor acquisition, the touchscreen interface, and alarm logic are still planned. The bootloader and host tools directories contain only placeholders.

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
