**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

CabinetGuard is an environmental monitoring project for a single equipment cabinet, built around the dual-core STM32H757XIH6 (CM7 and CM4). Each core runs FreeRTOS and has its own A/B application slots. CM7 receives firmware updates through the W5500, manages startup, and monitors both cores.

[Bootloader · Flash layout and startup](03_Firmware/01_Bootloader/README.md) · [Application · Builds and network updates](03_Firmware/02_Application/README.md)

## Dual-Core Startup and Firmware Updates

At power-on, the CM7 bootloader selects the CM7 application using the boot record in EEPROM. The CM7 application writes the target CM4 slot to shared memory and releases CM4. The CM4 BootStub validates the request and jumps to the selected image. The CM4 application reports its running slot and sends periodic heartbeats.

For **CM7 network updates**, the board connects to the Qt host and writes the incoming firmware to the inactive CM7 slot. After verifying the image, the board resets automatically and boots the new image on a trial basis. The application confirms the new slot after a period of stable operation. If two trial boots go unconfirmed, the board rolls back to the previous slot.

## Hardware Verification

| Test | Result |
| --- | --- |
| Dual-core startup | Each core can boot from either slot. CM7 receives the startup acknowledgment and periodic heartbeats from CM4. |
| Network updates | CM7 completed both A → B and B → A updates. The newly confirmed slot remained active after a power cycle. |
| Recovery | The device rejected oversized images, images linked for the wrong slot, and images with an incorrect CRC32. The original slot remained bootable after an interrupted transfer or power loss during a partial update. |

## Project Layout

| Directory | Contents |
| --- | --- |
| [01_Project_Management](01_Project_Management/) | Requirements, design, hardware selection, and test plans |
| [02_Reference](02_Reference/) | Reference material for the MCU, development board, memory, and peripherals |
| [03_Firmware/01_Bootloader](03_Firmware/01_Bootloader/README.md) | Two boot images, the CM7 bootloader and the CM4 BootStub |
| [03_Firmware/02_Application](03_Firmware/02_Application/README.md) | A and B application images for CM7 and CM4 |
| [04_Tools](04_Tools/) | [CM7 OTA acceptance script and test report](04_Tools/OTA/README.md) |

[Development roadmap](01_Project_Management/06_开发计划与测试规划/01_总览/CabinetGuard_版本开发计划.md) · [Boot and update diagrams](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/)

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
