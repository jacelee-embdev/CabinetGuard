[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · Dual-Core A/B Updates and Boot Confirmation

The CM7 and CM4 cores in [CabinetGuard](../../README.md) each run FreeRTOS. CM7 handles Ethernet, firmware updates, and startup for both cores. CM4 reports its running slot and publishes a heartbeat through shared memory. Network OTA updates target CM7 only.

## Key Changes and Implementation Steps

CM7 now uses the existing W5500 TCP connection for SOIP v2.0 firmware updates in place of the echo test.

1. **Configure the protocol.** [ota_config.h](CM7/02_System/Config/ota_config.h) defines packet sizes and timeouts. The [protocol module](CM7/01_APP/07_OTA/ota_protocol.c) builds and parses frames and checks each frame's CRC16.
2. **Create the OTA task.** [OS_Init()](CM7/01_APP/01_OS_Init/os_init.c) initializes the static queues and creates a dedicated [OTA task](CM7/01_APP/07_OTA/ota_task.c).
3. **Exchange data through two queues.** The [network task](CM7/01_APP/06_Network_Task/network_task.c) has exclusive access to the W5500. It posts incoming data with `OTA_PostRx()` and retrieves replies with `OTA_TakeTx()`.
4. **Manage the session.** The [OTA state machine](CM7/01_APP/07_OTA/ota_manager.c) reports the target slot on `GET_INFO` and issues a token on `BEGIN_SESSION`. It rejects new sessions during a trial boot.
5. **Erase and program the inactive slot.** The [firmware writer](CM7/01_APP/04_Firmware_Writer/firmware_writer.c) erases the slot on `ERASE`. `START_TRANSFER` supplies the image length and CRC32. Each `DATA` packet carries up to 512 bytes. The writer holds the first 32 bytes of the image in RAM.
6. **Verify, commit, and reset.** `END_TRANSFER` checks the received length. Once `VERIFY` confirms the image CRC32, the device writes the first 32 bytes to Flash, checks the vectors, and records the pending trial in EEPROM. The device resets as soon as the reply has been sent or after a 5-second timeout.
7. **Test on hardware.** The [acceptance script](../../04_Tools/OTA/cm7_acceptance.py) checks automatic reset, trial boot, and confirmation for both A → B and B → A updates.

## Build the CM7 Firmware

Check the board and host network settings in [network_config.h](CM7/02_System/Config/network_config.h). Run these commands from `03_Firmware/02_Application` to build an image for each slot.

```sh
make -C Makefile/CM7 APP_SLOT=A
make -C Makefile/CM7 APP_SLOT=B
```

| Running slot | Target slot | BIN file relative to `Makefile/CM7/` |
| --- | --- | --- |
| A | B · `0x080A0000` | `build_B/STM32H757XIH6_CM7_APP_B.bin` |
| B | A · `0x08020000` | `build_A/STM32H757XIH6_CM7_APP_A.bin` |

## Update Firmware with the Qt Host

1. In **OTA Upgrade**, select CM7 and TCP. Set the listening port to match `NETWORK_TCP_PORT` and click **Start Listening**.
2. Wait for the board to connect, then click **Read Device Info**. Use the table above to select the BIN file for the **target slot** and click **Upgrade**.
3. The device resets automatically after the host reports success. Keep the board powered for 60 seconds, then read the device information again. The running slot and the active slot in EEPROM should both match the new slot, and the pending flag should be clear. See the [bootloader guide](../01_Bootloader/README.md) for rollback behavior.

## Hardware Test Results

The [test report](../../04_Tools/OTA/README.md) shows that the device rejected oversized images, images linked for the wrong slot, and images with an incorrect CRC32. The board booted from the confirmed slot after a transfer interruption and after power loss during a partial update. The minimum free FreeRTOS heap was 4,464 bytes. The OTA task had 212 unused 32-bit words on its stack when sampled.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
