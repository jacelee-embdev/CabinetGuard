[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · Dual-Core A/B Updates and Boot Confirmation

The CM7 and CM4 cores in [CabinetGuard](../../README.md) each run FreeRTOS. Each core has its own A/B slot selection. Switching either core to a new slot resets the entire board. CM7 maintains the EEPROM boot records and manages IWDG1.

## Key Changes and Implementation Steps

V0.8.5 (`009-bootloader-ota`) supported local updates for CM7. This revision extends local updates to CM4 and adds a startup acknowledgment and a periodic heartbeat between the two cores.

### 1. Project Layout and Core Files

#### 1.1 Shared Modules

```text
Common/
├── 01_APP/
│   ├── 01_EEPROMPartitionMgr/
│   │   └── eeprom_partition_mgr.c/.h                 Boot records and trial management
│   ├── 02_FlashPartitionMgr/
│   │   └── flash_partition_mgr.c/.h                  Slot lookup and vector validation
│   ├── 03_CM4BootIPC/cm4_boot_ipc.c/.h               Boot requests and acknowledgments
│   └── 04_CM4HeartbeatIPC/
│       └── cm4_heartbeat_ipc.c/.h                    Shared heartbeat counter
├── 02_System/Config/
│   ├── eeprom_layout.h                               EEPROM region addresses and sizes
│   └── flash_layout.h                                Flash layout for both cores
├── 03_Middlewares_User/
│   ├── 00_Port/
│   │   ├── Debug/
│   │   │   └── debug.c/.h                            Debug output and RTT initialization
│   │   ├── ElogInit/elog_init.c/.h                   Logger initialization
│   │   └── SystemView/system_view.c/.h               SystemView integration
│   ├── CRC/crc.c/.h                                  CRC16 and CRC32
│   ├── EasyLogger/                                   Logging library
│   ├── SEGGER_RTT/                                   RTT debug channel
│   └── SystemView/                                   Tracing library
├── 04_BSP/                                           Reserved
└── Src/
    └── system_stm32h7xx_dualcore_boot_cm4_cm7.c      Vector table relocation
```

#### 1.2 CM7 Application

```text
CM7/
├── 01_APP/
│   ├── 01_OS_Init/os_init.c/.h                       Application task creation
│   ├── 02_Watchdog_Task/watchdog_task.c/.h           Core health checks and boot confirmation
│   ├── 03_Test_Task/test_task.c/.h                   RTT commands and fault injection
│   ├── 04_Firmware_Writer/firmware_writer.c/.h       Chunked writes and CRC validation
│   └── 05_CM4_Boot_Mgr/cm4_boot_mgr.c/.h             CM4 slot selection, confirmation and rollback
├── 02_System/                                        Reserved
├── 03_Middlewares_User/                              Reserved
├── 04_BSP/
│   ├── EEPROM/bsp_eeprom.c/.h                        Mutex-protected EEPROM access
│   ├── Flash/bsp_flash.c/.h                          Internal flash erase and programming
│   ├── MPU/bsp_mpu.c/.h                              Memory attributes and cache policy
│   └── Watchdog/bsp_watchdog.c/.h                    Heartbeats, watchdog refresh and reset cause
└── Core/
    ├── Inc/
    │   ├── main.h                                    Entry point declarations
    │   ├── stm32h7xx_hal_conf.h                      HAL configuration
    │   └── FreeRTOSConfig.h                          Kernel and scheduler settings
    └── Src/
        ├── main.c                                    Peripheral initialization and CM4 startup
        ├── freertos.c                                Task creation and default task heartbeat
        ├── i2c.c, iwdg.c                             I2C4 and IWDG1
        ├── gpio.c, tim.c, usart.c                    GPIO, timer and UART setup
        ├── stm32h7xx_it.c                            Interrupt handlers
        ├── stm32h7xx_hal_msp.c                       Low-level HAL initialization
        ├── stm32h7xx_hal_timebase_tim.c              HAL time base
        └── syscalls.c, sysmem.c                      System calls and heap management
```

#### 1.3 CM4 Application

```text
CM4/
├── 01_APP/
│   ├── 01_OS_Init/os_init.c/.h                       Heartbeat task creation
│   └── 02_Heartbeat_Task/heartbeat_task.c/.h         Periodic heartbeat updates
├── 02_System/                                        Reserved
├── 03_Middlewares_User/                              Reserved
├── 04_BSP/                                           Reserved
└── Core/
    ├── Inc/
    │   ├── main.h                                    Entry point declarations
    │   ├── stm32h7xx_hal_conf.h                      HAL configuration
    │   └── FreeRTOSConfig.h                          Kernel and scheduler settings
    └── Src/
        ├── main.c                                    Enable interrupts and start the application
        ├── freertos.c                                Task creation and startup acknowledgment
        ├── stm32h7xx_it.c                            Interrupt handlers
        ├── stm32h7xx_hal_msp.c                       Low-level HAL initialization
        ├── stm32h7xx_hal_timebase_tim.c              HAL time base
        └── syscalls.c, sysmem.c                      System calls and heap management
```

#### 1.4 Project Configuration, Dependencies and Build Files

```text
02_Application/
├── STM32H757XIH6.ioc                                 Dual-core CubeMX configuration
├── Drivers/                                          CMSIS and HAL
├── Middlewares/Third_Party/FreeRTOS/                 FreeRTOS kernel and CMSIS-RTOS adapter
├── Makefile/
│   ├── Makefile                                      Build both cores
│   ├── CM7/
│   │   ├── Makefile                                  CM7 build rules
│   │   ├── startup_stm32h757xx_CM7.s                 Reset handler and vector table
│   │   ├── stm32h757xx_flash_CM7_slot_APP_A.ld       Slot A linker script
│   │   └── stm32h757xx_flash_CM7_slot_APP_B.ld       Slot B linker script
│   └── CM4/
│       ├── Makefile                                  CM4 build rules
│       ├── startup_stm32h757xx_CM4.s                 Reset handler and vector table
│       ├── stm32h757xx_flash_CM4_slot_APP_A.ld       Slot A linker script
│       └── stm32h757xx_flash_CM4_slot_APP_B.ld       Slot B linker script
└── .vscode/
    ├── tasks.json                                    Build tasks
    └── launch.json                                   Flash and debug settings
```

### 2. Implementation Steps

#### 2.1 Build four independent images

Two new linker scripts define the CM4 slots. For each core, `APP_SLOT` selects the slot at build time and `SystemInit()` sets VTOR to the corresponding base address.

| Core | App A | App B |
| --- | --- | --- |
| CM7 | `0x08020000` | `0x080A0000` |
| CM4 | `0x08120000` | `0x081A0000` |

#### 2.2 Start CM4 and confirm its trial image

1. CM7 selects the CM4 slot from the EEPROM boot record, writes the target address to non-cacheable SRAM4, clears the heartbeat counter and releases CM4.
2. When the [BootStub](../01_Bootloader/README.md) transfers control, the CM4 application prints its version, slot and vector table address. It starts FreeRTOS directly, skipping the STOP wait for HSEM0.
3. The CM4 default task sends a single `Alive` acknowledgment. CM7 confirms the CM4 trial image if the acknowledgment arrives within 10 seconds and the reported slot matches the request. CM7 confirms its own image after 50 seconds of stable operation.

#### 2.3 Monitor both cores at runtime

The CM4 heartbeat task updates a shared counter every 2 seconds. CM7 checks it every 2 seconds. If the counter stays unchanged for more than 8 seconds, CM7 stops refreshing IWDG1. The watchdog resets the board, and both cores restart from their confirmed slots.

#### 2.4 Request an update over RTT

First flash the target image to the inactive slot. CM7 checks the image length, startup vectors and CRC32. If all checks pass, it records the pending trial in EEPROM and resets the system.

| Command | Purpose |
| --- | --- |
| `status` | Show the slots and remaining trial counts for both cores |
| `upgrade` / `upgrade_cm4` | Request a CM7 or CM4 update, respectively. Both commands take `<slot> <bytes> <0xCRC32> <version>` |
| `fail` | Simulate a hang during an unconfirmed CM7 trial only |

## Build and On-Board Verification

Open the Application project root in VS Code and run [Build All](.vscode/tasks.json). Each core's `build_A/` and `build_B/` directories contain its two BIN files. Flash each of the four images at the address listed above. The current F5 configuration still points to the old build paths.

To build just the slot B images and generate the CM7 RTT command, run the following from the Application project root.

```bash
make -C Makefile/CM4 APP_SLOT=B
make -C Makefile/CM7 APP_SLOT=B upgrade-command
```

| On-board tests for both cores | Result |
| --- | --- |
| Switch between A and B in both directions and reject CRC mismatches and invalid vectors | ✅ Passed |
| Roll back after two hangs before confirmation and reset without rollback after confirmation | ✅ Passed |
| Keep the original slot after power loss with a partial image and retry after power loss during a trial | ✅ Passed |

We used J-Link to simulate a partial transfer and restored the complete image by flashing it again. Network OTA updates and resumable transfers are not yet implemented. Power loss during an individual flash or EEPROM write remains untested.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
