**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

CabinetGuard is an environmental monitor for a single equipment cabinet, built around the dual-core STM32H757XIH6 microcontroller. The goal is to monitor temperature, humidity, and water leaks continuously while offline. The touchscreen will distinguish environmental alarms from sensor faults. The device will record when each alarm starts and clears so maintenance staff can export the logs over Ethernet.

> **Current progress** On-board tests verified local firmware writes on the Cortex-M7 (CM7). The bootloader starts App A, which writes the image to slot B in packets and verifies its CRC32. Network transfers, trial boots from slot B and rollback are still pending.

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
│   ├── 01_Bootloader/                  # Bare-metal CM7 bootloader
│   └── 02_Application/                 # CM7 App A (FreeRTOS)
└── 04_Tools/                           # Host applications and utilities
```

The [development overview](01_Project_Management/06_开发计划与测试规划/01_总览/) includes the version roadmap and a table of hardware and software interface assignments. The [hardware references](02_Reference/) are organized by microcontroller, development board, and peripheral module.

## Current firmware

The two firmware images occupy separate flash partitions, so both can reside on the same board. The Cortex-M7 (CM7) runs both images. The Cortex-M4 (CM4) remains asleep.

| Project | Flash start address | Partition size | Current role |
| --- | --- | --- | --- |
| [Bootloader](03_Firmware/01_Bootloader/README.md) | `0x08000000` | 128 KiB | Runs without an operating system. Checks the execution context, initial stack pointer, and reset entry point, then resets the peripherals it used and clears pending interrupts before jumping to App A. |
| [Application](03_Firmware/02_Application/README.md) | `0x08020000` | 384 KiB | App A takes over interrupt handling, starts FreeRTOS and can write firmware to the inactive slot in packets. |

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
