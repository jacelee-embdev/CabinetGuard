[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · CM7 Slot Selection and CM4 BootStub

After a reset, the [CabinetGuard](../../README.md) bootloader selects and starts the CM7 application. The [CM7 application](../02_Application/README.md) then selects the CM4 slot, releases CM4, and waits for a startup acknowledgment.

## Key Changes and Implementation Steps

The dual-core boot sequence is unchanged from v0.8.6. This project adds no new files or APIs. The CM7 application handles W5500 initialization, TCP transfers, and reconnection.

### Project Structure

| Directory | Key files and responsibilities |
| --- | --- |
| `Common/Src/` | System initialization and vector table configuration for both cores |
| `CM7/01_APP/` | `bootloader.c/.h` selects the CM7 application and jumps to it. `eeprom_partition_mgr.c/.h` maintains two copies of the boot record and tracks trial boot attempts. Both cores use `flash_partition_mgr.c/.h` to look up partitions and validate vectors. |
| `CM7/02_System/Config/` | `boot_config.h`, `eeprom_layout.h`, and `flash_layout.h` define boot handoff flags and memory layouts. |
| `CM7/03_Middlewares_User/` | CRC, EasyLogger, SEGGER RTT, and SystemView |
| `CM7/04_BSP/` | EEPROM, internal Flash, MPU, and cache configuration |
| `CM4/01_BootStub/` | `boot_stub.c/.h` validates the request from the CM7 application and jumps to the selected CM4 slot. |
| `CM7/Core/`, `CM4/Core/`, `Drivers/` | Entry points, peripheral initialization, interrupt handlers, and HAL for both cores |
| `Makefile/`, `.vscode/` | Startup files, linker scripts, and build and debug settings for both cores |

## Boot Addresses and Flash Partitions

The [CM4 linker script](Makefile/CM4/stm32h757xx_flash_CM4.ld) confines the BootStub to the first sector of Bank 2. The [CM4 Makefile](Makefile/CM4/Makefile) builds the BootStub together with the Flash partition manager.

| Partition | CM7 base address | CM4 base address | Size per core |
| --- | --- | --- | ---: |
| Bootloader / BootStub | `0x08000000` | `0x08100000` | 128 KB |
| App A | `0x08020000` | `0x08120000` | 384 KB |
| App B | `0x080A0000` | `0x081A0000` | 384 KB |

In STM32CubeProgrammer, open **Option Bytes**, select `BCM7`, and clear `BCM4`. With `BOOT0=0`, the boot addresses for the two cores point to the Bootloader and BootStub entries in the table.

**CM7 slot selection.** [Bootloader_Run()](CM7/01_APP/01_Bootloader/bootloader.c) reads the EEPROM and checks the trial boot record and the target image's vectors. It logs a warning if CM4 is already enabled. During normal startup, the CM7 application writes the request to SRAM4 before releasing CM4.

**CM4 handoff.** [CM4 main.c](CM4/Core/Src/main.c) calls [BootStub_Run()](CM4/01_BootStub/boot_stub.c) before HAL initialization. The BootStub reads and clears the request flag, then validates the slot base address, initial stack pointer, and reset vector. If all checks pass, it sets VTOR, loads MSP, and jumps to the application. Otherwise, it writes an error code to SRAM4 and waits for a reset. The CM7 application manages CM4 retries and rollback.

## Debugging

The Bootloader and Application projects share the RTT control block at `0x38000000`. The BootStub does not initialize logging. To diagnose startup issues, inspect the request flag at `0x3800F010`, the target address at `0x3800F014`, and the execution status at `0x3800F024`.

## Build and Hardware Verification

Run these commands from the Bootloader project root.

```bash
make -C Makefile/CM4
make -C Makefile/CM7
```

Each core's ELF file is in its respective `build/` directory. In VS Code, select [Flash CM4 + CM7, Debug CM7](.vscode/launch.json) and press F5 to flash both images. This configuration does not build them automatically.

| Integration test on v0.8.6 | Result |
| --- | --- |
| The CM7 Bootloader and CM4 BootStub each start the application in their selected A/B slot. | ✅ Passed |
| After two consecutive unconfirmed trial boots, the next boot restores the confirmed slot. | ✅ Passed |
| After a power interruption during a trial boot, the system retries if attempts remain. | ✅ Passed |

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
