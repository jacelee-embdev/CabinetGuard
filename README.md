**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

CabinetGuard is an environmental monitor for a single equipment cabinet, built around the STM32H757XIH6. The project aims to monitor temperature, humidity, and water leaks even when the network is down. The touchscreen will distinguish environmental alarms from sensor faults. The device will record when each alarm starts and clears so maintenance staff can export the logs over Ethernet.

> **W5500 Ethernet communication has passed hardware tests.** The Cortex-M7 (CM7) drives the W5500 over SPI1 and connects to a TCP server on a PC. The board echoes received data unchanged and reconnects automatically when the Ethernet cable is plugged back in or the server restarts. The current implementation supports communication tests. OTA firmware transfer and programming are still pending.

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
│   └── 02_Application/                  Dual-core FreeRTOS application and W5500 networking
└── 04_Tools/                            Host software and utilities (reserved)
```

[Development roadmap](01_Project_Management/06_开发计划与测试规划/01_总览/CabinetGuard_版本开发计划.md) · [Boot and update diagrams](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/) · [Hardware references](02_Reference/)

## Dual-Core Startup and Firmware Builds

The [CM7 Bootloader](03_Firmware/01_Bootloader/README.md) uses the EEPROM boot record to select and start the CM7 application. The [CM7 application](03_Firmware/02_Application/README.md) then selects a slot for CM4, and the BootStub starts the CM4 application. Each core has its own A/B slots. A full build produces two boot images and four application images.

## Hardware Verification

- **Ethernet communication.** The W5500 passed ping, TCP echo, and automatic reconnection tests.
- **Dual-core A/B boot.** Hardware tests verified independent slot switching on each core, rejection of invalid firmware, rollback after failed trial boots, and retries after a power interruption.

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
