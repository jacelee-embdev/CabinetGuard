[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · CM7 Slot Selection and CM4 BootStub

After a reset, the [CabinetGuard](../../README.md) bootloader selects and starts the CM7 application. The [CM7 application](../02_Application/README.md) then selects the CM4 slot, starts the CM4 BootStub and waits for the CM4 application to acknowledge startup.

## Key Changes and Implementation Steps

This revision adds a fixed CM4 boot entry point to the design from V0.8.5 (`009-bootloader-ota`). The BootStub jumps to App A or App B at the address supplied by the CM7 application.

### 1. Project Layout and Core Files

#### 1.1 Shared Startup Code

```text
Common/
└── Src/
    └── system_stm32h7xx_dualcore_boot_cm4_cm7.c      System initialization for both cores
```

#### 1.2 CM7 Bootloader

```text
CM7/
├── 01_APP/
│   ├── 01_Bootloader/bootloader.c/.h                 CM7 slot selection, cleanup and handoff
│   ├── 02_EEPROMPartitionMgr/
│   │   └── eeprom_partition_mgr.c/.h                 Redundant boot records and trial counter
│   └── 03_FlashPartitionMgr/
│       └── flash_partition_mgr.c/.h                  Slot lookup and vector checks for both cores
├── 02_System/Config/
│   ├── boot_config.h                                 Boot handoff marker
│   ├── eeprom_layout.h                               EEPROM region addresses and sizes
│   └── flash_layout.h                                Flash layout for both cores
├── 03_Middlewares_User/
│   ├── 00_Port/
│   │   ├── Debug/
│   │   │   ├── debug.c/.h                            Debug output and RTT initialization
│   │   │   └── debug_config.h                        Debug settings
│   │   ├── ElogInit/elog_init.c/.h                   Logger initialization
│   │   └── SystemView/system_view.c/.h               SystemView integration
│   ├── CRC/crc.c/.h                                  CRC16 and CRC32
│   ├── EasyLogger/                                   Logging library
│   ├── SEGGER_RTT/                                   RTT debug channel
│   └── SystemView/                                   Tracing library
├── 04_BSP/
│   ├── EEPROM/bsp_eeprom.c/.h                        EEPROM reads and writes
│   ├── Flash/bsp_flash.c/.h                          Internal flash erase and programming
│   └── MPU/bsp_mpu.c/.h                              Memory attributes and cache policy
└── Core/
    ├── Inc/
    │   ├── main.h                                    Entry point declarations
    │   └── stm32h7xx_hal_conf.h                      HAL configuration
    └── Src/
        ├── main.c                                    Bare-metal initialization and boot entry
        ├── i2c.c, iwdg.c                             I2C4 and IWDG1
        ├── gpio.c, tim.c, usart.c                    GPIO, timer and UART setup
        ├── stm32h7xx_it.c                            Interrupt handlers
        ├── stm32h7xx_hal_msp.c                       Low-level HAL initialization
        └── syscalls.c, sysmem.c                      System calls and heap management
```

#### 1.3 CM4 BootStub

```text
CM4/
├── 01_BootStub/boot_stub.c/.h                        Check request and vectors, jump or report an error
└── Core/
    ├── Inc/
    │   ├── main.h                                    Entry point declarations
    │   └── stm32h7xx_hal_conf.h                      HAL configuration
    └── Src/
        ├── main.c                                    BootStub entry point
        ├── stm32h7xx_it.c                            Interrupt handlers
        ├── stm32h7xx_hal_msp.c                       Low-level HAL initialization
        └── syscalls.c, sysmem.c                      System calls and heap management
```

#### 1.4 Project Configuration, Dependencies and Build Files

```text
01_Bootloader/
├── STM32H757XIH6.ioc                                 Dual-core CubeMX configuration
├── Drivers/                                          CMSIS and HAL
├── Makefile/
│   ├── Makefile                                      Build both cores
│   ├── CM7/
│   │   ├── Makefile                                  CM7 build rules
│   │   ├── startup_stm32h757xx_CM7.s                 Reset handler and vector table
│   │   └── stm32h757xx_flash_CM7.ld                  Bootloader linker script
│   └── CM4/
│       ├── Makefile                                  CM4 build rules
│       ├── startup_stm32h757xx_CM4.s                 Reset handler and vector table
│       └── stm32h757xx_flash_CM4.ld                  BootStub linker script
└── .vscode/
    ├── tasks.json                                    Build tasks
    └── launch.json                                   Flash and debug settings
```

### 2. Implementation Steps

#### 2.1 Reserve a fixed entry point for CM4

The [CM4 linker script](Makefile/CM4/stm32h757xx_flash_CM4.ld) confines the BootStub to the first sector of Bank 2. The [CM4 Makefile](Makefile/CM4/Makefile) builds the BootStub with the flash partition manager.

| Region | CM7 base address | CM4 base address | Size per core |
| --- | --- | --- | ---: |
| Bootloader / BootStub | `0x08000000` | `0x08100000` | 128 KB |
| App A | `0x08020000` | `0x08120000` | 384 KB |
| App B | `0x080A0000` | `0x081A0000` | 384 KB |

#### 2.2 Let the CM7 application control when CM4 starts

In STM32CubeProgrammer, open **Option Bytes**, select `BCM7` and clear `BCM4`. For `BOOT0=0`, check that the two boot addresses match the Bootloader and BootStub entries in the table above.

[Bootloader_Run()](CM7/01_APP/01_Bootloader/bootloader.c) logs a warning if CM4 boot is already enabled. The CM7 application writes the boot request to SRAM4 before releasing CM4. This lets CM4 skip the STOP wait for an HSEM0 wakeup.

#### 2.3 Validate the request and jump to the application

[CM4 main.c](CM4/Core/Src/main.c) calls [BootStub_Run()](CM4/01_BootStub/boot_stub.c) before HAL initialization.

1. Read and clear the request marker. Check that the target address matches the base of CM4 slot A or B.
2. Validate the initial stack pointer and reset vector, set VTOR, load MSP and branch to the application.
3. If validation fails, write the error code to SRAM4 and wait for a reset. The BootStub leaves EEPROM unchanged. The CM7 application manages retries and rollback.

## Debugging

Both projects share the RTT control block at `0x38000000`. The BootStub runs without logging. To diagnose startup failures, inspect the request marker at `0x3800F010`, the target address at `0x3800F014` and the BootStub status at `0x3800F024`.

## Build and On-Board Verification

Run these commands from the Bootloader project root.

```bash
make -C Makefile/CM4
make -C Makefile/CM7
```

Each core's `build/` directory contains its ELF file. In VS Code, select [Flash CM4 + CM7, Debug CM7](.vscode/launch.json) and press F5 to flash both images. This configuration does not build them automatically.

| Integration test | Result |
| --- | --- |
| CM7 Bootloader and CM4 BootStub each start their respective A and B images | ✅ Passed |
| After two consecutive unconfirmed trials, the next boot returns to the confirmed slot | ✅ Passed |
| After power loss during a trial, startup retries if attempts remain | ✅ Passed |

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
