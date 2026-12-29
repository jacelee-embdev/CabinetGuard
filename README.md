**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

CabinetGuard is an environmental monitor for a single equipment cabinet, built around the STM32H757XIH6. The project aims to monitor temperature, humidity and water leaks even when the network is down. The touchscreen will distinguish environmental alarms from sensor faults. The device will record when each alarm starts and clears so maintenance staff can export the logs over Ethernet.

> **Local A/B updates have passed on-board tests on both cores.** The Cortex-M7 (CM7) and Cortex-M4 (CM4) each have two application slots, A and B. An update can switch just one core to a different image. The whole board resets, and the other core restarts from its original slot. The next phase will add OTA updates over Ethernet using the W5500.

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
│   └── 02_Application/                  FreeRTOS applications for both cores
└── 04_Tools/                            Host software and utilities (reserved)
```

[Development roadmap](01_Project_Management/06_开发计划与测试规划/01_总览/CabinetGuard_版本开发计划.md) · [Boot and update diagrams](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/) · [Hardware references](02_Reference/)

## How the Two Cores Start

1. **CM7 starts first.** The bare-metal bootloader reads the boot record from external EEPROM, selects CM7 slot A or B, validates the vector table and jumps to the application.
2. **The CM7 application starts CM4.** It selects the CM4 slot independently, writes the target address to shared RAM and releases CM4. The CM4 BootStub validates the request and jumps to the selected application.
3. **Each core has its own boot confirmation.** CM4 reports successful startup through shared RAM. CM7 checks the reported slot and updates EEPROM. CM7 confirms its own image after 50 seconds of stable operation. It monitors both cores' heartbeats and refreshes the watchdog at runtime.

## Local Updates and Debugging

| Project | Build output | Getting started |
| --- | --- | --- |
| [Bootloader](03_Firmware/01_Bootloader/README.md) | 2 boot images | Check the boot options for both cores, then flash the CM7 Bootloader and CM4 BootStub |
| [Application](03_Firmware/02_Application/README.md) | 4 application images | Build slots A and B for each core and flash each image at its link address |

Connect to RTT channel 0 through J-Link and send `status` to check both cores' slots. After flashing the target image, use `upgrade` for CM7 or `upgrade_cm4` for CM4. Use the byte count and CRC32 of the exact BIN file you flashed.

## On-Board Verification

| Test scenario | Observed behavior on CM7 and CM4 |
| --- | --- |
| A → B and B → A | Each core can switch slots independently and retain its confirmed selection. |
| CRC32 mismatch, invalid initial stack pointer or invalid reset vector | The system rejects the update and keeps the current image running. |
| Hang during a trial boot | After two consecutive unconfirmed trials, the next boot returns to the confirmed slot. |
| Hang after boot confirmation | IWDG1 resets the board. Both cores retain their confirmed slots. |
| Power loss with a partial image in the inactive slot | The board boots from the original slot and rejects the incomplete image. |
| One power interruption before trial confirmation | The system uses a remaining attempt to retry the new image and confirms it after a successful boot. |

We used J-Link to simulate a partial transfer and restored the complete image by flashing it again. Resumable transfers are not yet implemented. Interrupted network transfers and power loss during an individual flash or EEPROM write remain untested.

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
