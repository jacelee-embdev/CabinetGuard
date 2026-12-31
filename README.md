**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

CabinetGuard is an environmental monitor for a single equipment cabinet, built around the STM32H757XIH6. The project aims to monitor temperature, humidity, and water leaks even when the network is down. The touchscreen will distinguish environmental alarms from sensor faults. The device will record when each alarm starts and clears so maintenance staff can export the logs over Ethernet.

> **Dual-core OTA updates passed on-board functional tests.** The Cortex-M7 (CM7) connects to a PC's TCP server through the W5500. Each update writes the inactive slot of either CM7 or Cortex-M4 (CM4). Both cores restart, and the other core keeps its original slot. If two trial boots go unconfirmed, the system returns the target core to its last confirmed slot.

## Project Layout

```text
CabinetGuard/
├── 01_Project_Management/               Requirements, design and test plans
│   ├── 01_需求分析/                     Requirements
│   ├── 02_功能定义与功能图谱/           Features and functional map
│   ├── 03_技术方案分析与制定/           Technical design
│   ├── 04_硬件选型/                     Hardware selection
│   ├── 05_设计风险分析/                 Design risk assessment
│   └── 06_开发计划与测试规划/           Development and test plans
│       ├── 01_总览/                     Roadmap and interface assignments
│       └── 02_Bootloader与OTA开发/      Bootloader and OTA design
├── 02_Reference/                        Hardware references
│   ├── 01_MCU/
│   ├── 02_Development_Board/
│   ├── 03_SDRAM/
│   ├── 04_SD_NAND/
│   ├── 05_W5500/
│   ├── 06_LCD_Touch/
│   ├── 07_Temperature_Humidity/
│   ├── 08_Water_Leak/
│   ├── 09_EEPROM/
│   └── 10_RS485/
├── 03_Firmware/                         Embedded firmware
│   ├── 01_Bootloader/                   CM7 Bootloader and CM4 BootStub
│   └── 02_Application/                  Dual-core FreeRTOS application and OTA over W5500
└── 04_Tools/                            Reserved for project tools
```

[Development roadmap](01_Project_Management/06_开发计划与测试规划/01_总览/CabinetGuard_版本开发计划.md) · [Boot and update diagrams](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/) · [Hardware references](02_Reference/)

## Dual-Core Startup and Firmware Builds

The [CM7 Bootloader](03_Firmware/01_Bootloader/README.md) uses the EEPROM boot record to select and start the CM7 application. The [CM7 application](03_Firmware/02_Application/README.md) then selects a slot for CM4, and the BootStub starts the CM4 application. Each core has its own A/B slots. A full build produces two boot images and four application images.

## Hardware Verification

- The Qt host updated CM4 from B to A and back, then CM7 from A to B and back. All four boots were confirmed. The board finished on CM7 A and CM4 B.
- Hardware tests also covered disconnects, invalid images, CRC failures, failed trial boots on both cores, and recovery after a power cut partway through a CM4 transfer. See the [Application test procedure and results](03_Firmware/02_Application/README.md#qt-ota-tests).

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
