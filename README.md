**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

> **Development update** The [high-level design for the bootloader and over-the-air (OTA) firmware updates](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/) is complete. Eight diagrams cover the system architecture, Flash and EEPROM partitions, RAM layout, dual-core startup and coordination, the OTA update process, and rollback.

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
│       ├── 01_总览/                    # Version roadmap and interface assignments
│       └── 02_Bootloader与OTA开发/     # Bootloader and OTA design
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

The design gives CM7 and CM4 their own A/B application partitions and updates one core at a time. CM7 receives the firmware over Ethernet, writes it to the target core's inactive partition, and records the trial boot state in EEPROM. If the new firmware remains unconfirmed after the allowed number of boot attempts, the target core reverts to the last confirmed version.

You can build and debug the two projects in [03_Firmware](03_Firmware/) separately. In the [Bootloader](03_Firmware/01_Bootloader/README.md) project, each core runs its own bare-metal main loop. In the [Application](03_Firmware/02_Application/README.md) project, each core runs its own FreeRTOS instance. The bootloader cannot yet launch the application, and firmware updates and rollback have not yet been implemented.

Sensor acquisition, the touchscreen interface, and alarm logic are still planned. The host tools directory contains only a placeholder.

The [development overview](01_Project_Management/06_开发计划与测试规划/01_总览/) contains the version roadmap and the hardware and software interface assignment table. The [hardware references](02_Reference/) cover the STM32H757, the development board, storage, Ethernet, the LCD touchscreen, temperature and humidity sensors, water leak sensors, and RS485 communication.

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
