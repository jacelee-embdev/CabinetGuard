**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

> **v0.8.0** adds [component and module manuals](02_Reference/) and sets up two dual-core projects for future over-the-air (OTA) firmware updates. The projects include a bare-metal [Bootloader](03_Firmware/01_Bootloader/README.md) and a FreeRTOS [Application](03_Firmware/02_Application/README.md).

CabinetGuard is an environmental monitor for a single equipment cabinet, designed for the dual-core STM32H757 microcontroller. The first milestone is to monitor temperature, humidity, and water leaks continuously without a computer or network connection. The touchscreen will distinguish environmental alarms from sensor faults.

Later work will focus on recording when alarms start and clear and exporting logs over Ethernet so technicians can investigate events between inspections. OTA firmware updates depend on whether the site allows access to a maintenance network and scheduled downtime.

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
│   ├── 01_Bootloader/                  # Boot project (dual-core, bare-metal)
│   └── 02_Application/                 # App project (dual-core, FreeRTOS)
└── 04_Tools/                           # Host applications and utilities
```

## Current status

[02_Reference](02_Reference/) organizes technical documentation for the STM32H757, the development board, and peripheral components and modules by hardware category. It covers storage, Ethernet, the LCD touchscreen, temperature and humidity sensors, water leak sensors, and RS485 communication.

You can build and debug the two projects in [03_Firmware](03_Firmware/) separately. In the Bootloader project, each core runs its own bare-metal main loop. In the Application project, each core runs its own FreeRTOS instance. The bootloader cannot yet launch the application, and firmware updates and rollback are still planned.

The [project management folder](01_Project_Management/) contains six documents covering requirements, features, technical design, hardware selection, risks, and test planning. Sensor acquisition, the touchscreen interface, and alarm logic are still planned. The host tools directory contains only a placeholder.

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
