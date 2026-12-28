**English** | [简体中文](README_zh.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# CabinetGuard

CabinetGuard is an environmental monitor for a single equipment cabinet, built around the dual-core STM32H757XIH6 microcontroller. The goal is to monitor temperature, humidity, and water leaks continuously while offline. The touchscreen will distinguish environmental alarms from sensor faults. The device will record when each alarm starts and clears so maintenance staff can export the logs over Ethernet.

> **Current progress · V0.8.5** On-board tests verified that the CM7 can switch between App A and App B in both directions, reject images with a CRC32 mismatch, and confirm a successful trial boot. Independent watchdog (IWDG) reset and automatic rollback are implemented and await on-board testing.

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
│   └── 02_Application/                 # CM7 App A/B (FreeRTOS)
└── 04_Tools/                           # Host applications and utilities
```

The [development overview](01_Project_Management/06_开发计划与测试规划/01_总览/) includes the version roadmap and a table of hardware and software interface assignments. The [hardware references](02_Reference/) are organized by microcontroller, development board, and peripheral module.

## Current firmware

Only the Cortex-M7 (CM7) runs at this stage. The [bootloader](03_Firmware/01_Bootloader/README.md) reads the boot record from EEPROM and selects a slot. The [application](03_Firmware/02_Application/README.md) verifies the target image, requests a trial boot, and confirms the new slot after a successful trial.

| Firmware | Flash start address | Partition size |
| --- | --- | ---: |
| Bootloader | `0x08000000` | 128 KiB |
| App A | `0x08020000` | 384 KiB |
| App B | `0x080A0000` | 384 KiB |

## CM7 local upgrade test · App A → App B

### RTT log captured on the board

![RTT log showing the CM7 switching from App A to App B](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/CM7_AB_RTT_V0.8.5.png)

### Reading the log

**Bootloader → App A receives the command → System reset → Bootloader → App B trial boot → Slot B confirmed**

1. **The bootloader starts.** The CM7 starts at `0x08000000` and reads the EEPROM boot record. `Active slot : APP A`, `Pending slot : NONE`, and `Boot trial : 0` show that slot A is confirmed and no trial is pending.
2. **The bootloader starts App A.** After `Jumping to APP A`, the application reports `Running Slot : APP A` and the vector table address `0x08020000`.
3. **App A receives the upgrade command.** The RTT test task receives `upgrade B 53076 0xFB2A3A89 805` and verifies the image already programmed into slot B.
4. **App A saves the request and resets the system.** `Pending CM7 APP B, version=805. Resetting.` means the image passed verification and App A saved the trial request to EEPROM.
5. **The bootloader runs again.** It reads the boot record from EEPROM. The `Active slot` is still A, the `Pending slot` is B, and the bootloader decrements `Boot trial` from 3 to 2.
6. **App B starts its trial.** After `Jumping to APP B`, the application reports `Running Slot : APP B` and the vector table address `0x080A0000`. App B is running, but slot B is still unconfirmed.
7. **App B confirms slot B.** At 46.022 seconds, `Watchdog: Healthy` indicates that the default task is reporting its heartbeat. At 50.074 seconds, `Confirmed CM7 APP B.` marks slot B as confirmed.
8. **Check the final state.** The `status` command returns `running=B active=B pending=NONE trial=0`. Slot B is both running and confirmed, and the trial state is clear.

> **Repeating the test** Flash the bootloader and both application images first. After each rebuild, regenerate the upgrade command from the target BIN file.

## License

This project is licensed under the **MIT License**.Copyright (c) 2026 JesMicro. See the [LICENSE](LICENSE) file in the repository root for the full license text.
