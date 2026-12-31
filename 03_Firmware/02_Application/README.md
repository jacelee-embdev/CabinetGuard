[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · Dual-Core A/B Updates and Boot Confirmation

In [CabinetGuard](../../README.md), CM7 and CM4 each run FreeRTOS and have their own A/B application slots. The CM7 [network task](CM7/01_APP/06_Network_Task/network_task.c) connects to the Qt host through the W5500. The [OTA task](CM7/01_APP/07_OTA/ota_task.c) handles SOIP v2.0 requests. Each update targets one core. Both cores restart, and the other core keeps its original slot.

## Key Changes and Implementation Steps

The previous implementation on `main` supported network updates for CM7 only. This change adds CM4 updates and coordinates Flash access between the cores.

1. **Select the target.** The [OTA manager](CM7/01_APP/07_OTA/ota_manager.c) selects the core specified by `GET_INFO` and locks the inactive slot at `BEGIN_SESSION`. New sessions receive `Device busy` during a trial on either core.
2. **Pause CM4.** The [coordinator](CM7/01_APP/07_OTA/ota_coordinator.c) requests a hold through SRAM4. The [CM4 hold task](CM4/01_APP/03_Hold_Task/hold_task.c) acknowledges the request from [SRAM](Common/01_APP/05_CM4HoldIPC/cm4_hold_ipc.c) and enters STOP. The watchdog suspends CM4 heartbeat checks during the hold, which is limited to 120 seconds.
3. **Program Bank 2.** The [firmware writer](CM7/01_APP/04_Firmware_Writer/firmware_writer.c) checks that the hold is valid, erases the inactive CM4 slot and validates the vectors in the first chunk. It writes the first 32 bytes only after the CRC32 check passes.
4. **Resume and commit.** CM7 wakes CM4 through HSEM0 and waits for its acknowledgment before recording the pending trial in EEPROM. Cancellation or disconnection also releases the hold. If recovery fails, the watchdog task stops refreshing IWDG1.

## Build and startup

Open `03_Firmware/02_Application` in VS Code and run [Build All](.vscode/tasks.json) to build all four BINs. To build only CM4 slot A, run `make -C Makefile/CM4 APP_SLOT=A`. The outputs are in `build_A/` and `build_B/` under each core's Makefile directory. The current F5 configuration points to an older ELF.

Before migrating from older firmware, back up Flash and EEPROM. Follow the [partition table](../01_Bootloader/README.md) to flash the CM7 application with dual-core OTA support and the CM4 application with hold support locally. Keep BCM4 disabled. The CM7 Bootloader selects the CM7 slot. The CM7 application selects the CM4 slot and starts CM4. The BootStub jumps to the selected application.

## Qt OTA tests

Configure the PC address and TCP listener to match `NETWORK_HOST` and `NETWORK_TCP_PORT` in [network_config.h](CM7/02_System/Config/network_config.h). Once connected, select the target core, read the device information and choose the BIN for the target address. Selecting the wrong file can erase the inactive slot.

Let the board reset automatically and wait for the RTT confirmation before continuing. All four updates passed on 2026-12-31 using the Qt host and W5500.

| Update | Target address | Observed confirmation | Other core |
| --- | --- | --- | --- |
| CM4 B → A | `0x08120000` | `[2.126] CM4 APP A confirmed.` | CM7 A |
| CM4 A → B | `0x081A0000` | `[2.126] CM4 APP B confirmed.` | CM7 A |
| CM7 A → B | `0x080A0000` | `[50.090] Confirmed CM7 APP B.` | CM4 B |
| CM7 B → A | `0x08020000` | `[50.090] Confirmed CM7 APP A.` | CM4 B |

The [CM4 boot manager](CM7/01_APP/05_CM4_Boot_Mgr/cm4_boot_mgr.c) checks the Alive reply and running slot. The [watchdog task](CM7/01_APP/02_Watchdog_Task/watchdog_task.c) polls every two seconds and confirms CM7 after at least 50 seconds of healthy operation. Two unconfirmed trials trigger rollback on the next boot.

Hardware tests also covered eight consecutive alternating updates, rollback after failed boots on each core, disconnects, CRC errors and recovery after a power cut once CM4 had received 8 KiB. This round did not separately test session idle timeout, power loss during a single programming operation or long-term endurance. An earlier CM4 startup acknowledgment timeout remains unexplained. The final builds differ from the tested images only in the version string and have not been retested on the board. The CM4 linker still reports an RWX segment.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
