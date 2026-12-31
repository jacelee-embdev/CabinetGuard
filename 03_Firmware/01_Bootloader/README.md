[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · CM7 Slot Selection and CM4 BootStub

When [CabinetGuard](../../README.md) powers on, the CM7 bootloader selects and starts the CM7 application. The [CM7 application](../02_Application/README.md) then selects the CM4 slot, and the [CM4 BootStub](CM4/01_BootStub/boot_stub.c) jumps to the application in that slot.

## Key Changes and Implementation Steps

The bootloader code and boot sequence are unchanged. The CM7 application receives and verifies the firmware, then records the slot to try in EEPROM. After reset, the bootloader uses that record to select the boot slot.

## How CM7 Selects a Boot Slot

[Bootloader_Run()](CM7/01_APP/01_Bootloader/bootloader.c) reads the [EEPROM boot record](CM7/01_APP/02_EEPROMPartitionMgr/eeprom_partition_mgr.c), selects a slot based on the trial status, and checks the vectors before jumping to the application.

| Boot record | Bootloader action |
| --- | --- |
| No trial pending | Boot the confirmed slot. |
| Trial attempts remaining | Decrement the remaining count before booting the new slot. The original slot stays confirmed during the trial. |
| Two attempts without confirmation | On the next reset, clear the pending flag and roll back to the original slot. |

After the new firmware runs reliably for at least 50 seconds, the [CM7 watchdog task](../02_Application/CM7/01_APP/02_Watchdog_Task/watchdog_task.c) marks the new slot as confirmed. After a reset, check the RTT log for `Active slot`, `Pending slot`, and `Boot trial`.

## How CM4 Starts

The CM7 application writes the target address to SRAM4 before releasing CM4. The [CM4 entry point](CM4/Core/Src/main.c) calls `BootStub_Run()` before HAL initialization. BootStub checks the request tag, slot base address, initial stack pointer, and reset vector. It then sets VTOR, loads MSP, and jumps to the application. The CM4 application acknowledges startup and updates its heartbeat periodically.

BootStub runs without logging. To trace startup, inspect the request tag at `0x3800F010`, target address at `0x3800F014`, and status at `0x3800F024`.

## Boot Configuration and Flash Layout

With `BOOT0=0`, enable `BCM7` and disable `BCM4` in the option bytes. Set the boot addresses for the two cores to the Bootloader and BootStub entries below.

| [Flash partition](CM7/02_System/Config/flash_layout.h) | CM7 base address | CM4 base address | Size per core |
| --- | --- | --- | ---: |
| Bootloader / BootStub | `0x08000000` | `0x08100000` | 128 KiB |
| App A | `0x08020000` | `0x08120000` | 384 KiB |
| App B | `0x080A0000` | `0x081A0000` | 384 KiB |

## Build and Hardware Verification

Run these commands from `03_Firmware/01_Bootloader`. Each build places its output in the corresponding core's `build/` directory.

```sh
make -C Makefile/CM4
make -C Makefile/CM7
```

Hardware tests verified CM7 slot switching in both directions, rollback after failed trials, and retry after a power interruption. CM4 tests verified the jump to the selected slot, startup acknowledgment, and continued heartbeat updates.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
