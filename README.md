**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

> **Development update** The [high-level design for the bootloader and over-the-air (OTA) firmware updates](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/) is complete. [Eight diagrams](#bootloader-and-ota-diagrams) cover the system architecture, Flash and EEPROM partitions, RAM layout, dual-core startup and coordination, the OTA update process, and rollback.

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

## Bootloader and OTA diagrams

Select a diagram to view it at full resolution. The labels are in Chinese. [Browse the editable draw.io files](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/).

**01 · System architecture**

[![Core and peripheral connections](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/01_系统架构设计_Bootloader与OTA总体架构图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/01_系统架构设计_Bootloader与OTA总体架构图.drawio.png)

<details>
<summary>02 · Flash partitions</summary>

[![A/B slots for both cores](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/02_存储空间设计_Flash分区图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/02_存储空间设计_Flash分区图.drawio.png)

</details>

<details>
<summary>03 · RAM layout</summary>

[![Shared memory layout](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/03_存储空间设计_RAM布局图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/03_存储空间设计_RAM布局图.drawio.png)

</details>

<details>
<summary>04 · EEPROM partitions</summary>

[![Redundant boot records](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/04_存储空间设计_EEPROM分区图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/04_存储空间设计_EEPROM分区图.drawio.png)

</details>

<details>
<summary>05 · Dual-core startup</summary>

[![Dual-core boot confirmation](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/05_运行流程设计_双核启动流程图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/05_运行流程设计_双核启动流程图.drawio.png)

</details>

<details>
<summary>06 · OTA update flow</summary>

[![Transfer and trial boot](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/06_运行流程设计_OTA升级流程图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/06_运行流程设计_OTA升级流程图.drawio.png)

</details>

<details>
<summary>07 · Inter-core signaling</summary>

[![Dual-core synchronization](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/07_运行流程设计_双核交互时序图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/07_运行流程设计_双核交互时序图.drawio.png)

</details>

<details>
<summary>08 · Firmware update state machine and rollback</summary>

[![Trial boot and rollback](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/08_可靠性设计_固件升级状态机与回滚机制图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/08_可靠性设计_固件升级状态机与回滚机制图.drawio.png)

</details>

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
