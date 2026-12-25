[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · Interrupt Handoff and FreeRTOS Startup in CM7 App A

The [Bootloader](../01_Bootloader/README.md) launches the **[CabinetGuard](../../README.md) application** from the App A slot on the Cortex-M7 (CM7). The application starts FreeRTOS. CM4 startup, over-the-air (OTA) updates and trial boot confirmation are outside the current scope.

## Key Changes and Implementation Steps

Compared with V0.8.1 (`009-bootloader-ota`), the application now starts at `0x08020000` and takes over interrupt handling from the bootloader.

### 1. Update the startup sequence in [main.c](CM7/Core/Src/main.c)

1. Comment out `DUAL_CORE_BOOT_SYNC_SEQUENCE` so CM7 skips both the wait for CM4 and the HSEM0 wake-up signal.
2. The bootloader masks interrupts before the jump. Call `__enable_irq()` in `USER CODE BEGIN 1` to clear `PRIMASK` and re-enable interrupts globally.
3. Call `__HAL_RCC_HSEM_CLK_ENABLE()` separately in the `SysInit` user code section. The Debug module still needs HSEM1 to serialize log output.
4. Call `Debug_RttInit()` to take over the shared RTT buffers, then initialize SystemView, Debug and EasyLogger.

### 2. Relocate the vector table in [SystemInit()](Common/Src/system_stm32h7xx_dualcore_boot_cm4_cm7.c)

This step runs before `main()`.

1. Enable `USER_VECT_TAB_ADDRESS` only when both `CORE_CM7` and `APP_SLOT_A` are defined.
2. In the CM7 flash branch, keep `FLASH_BANK1_BASE` and set `VECT_TAB_OFFSET` to `0x00020000U` so that `SCB->VTOR` points to `0x08020000`.
3. Read the word at `0x3800F020` in SRAM4. Clear it if it matches `0xB00710AD`, then execute `__DSB()` and `__ISB()`. This flag marks the handoff from the CM7 bootloader to the application. RTT initialization checks the control block independently.

### 3. Log application startup in [freertos.c](CM7/Core/Src/freertos.c)

Print the startup message once in `StartDefaultTask()`, before the `for (;;)` loop. Inside the loop, call `vTaskDelay(pdMS_TO_TICKS(5000U))` before printing `System Running...`. This changes the log interval from 1 second to 5 seconds.

### 4. Update the [CM7 linker script](Makefile/CM7/stm32h757xx_flash_CM7.ld)

Change the flash origin from `0x08000000` to `0x08020000` and the length from `1024K` to `384K`.

### 5. Update the [CM7 Makefile](Makefile/CM7/Makefile)

Add `-DAPP_SLOT_A` to `C_DEFS` to enable vector table relocation and handoff flag handling for App A.

## Troubleshooting

### 1. The default task ran but the startup message was missing

- **Symptoms** — The call to `log_i()` in `main()` produced no visible startup message. Removing the VTOR value from the message had no effect.
- **Diagnosis** — The [EasyLogger port](Middlewares_User/EasyLogger/port/elog_port.c) calls `xSemaphoreCreateMutex()` in `elog_port_init()`. Creating the mutex enters a FreeRTOS critical section and can leave `BASEPRI` nonzero before the scheduler starts. At that point, `elog_port_output_lock()` skips the mutex, but `elog_port_output()` still calls `Debug_Write()`. When `Debug_Lock()` reads a nonzero `BASEPRI`, it fails immediately. `Debug_Write()` returns `-1` and the port drops the record before it ever waits for HSEM1.
- **Fix** — Keep `Elog_Init()` in `main()` and move only the startup message to the beginning of the default task, where the scheduler is already running.

### 2. Old logs and garbled text appeared in a burst after reset

- **Symptoms** — In less than 1 second, the viewer displayed records with timestamps as high as 74 seconds. Normal output then resumed. The old records came from `freertos.c:123` at 1-second intervals. The current build logs every 5 seconds from line 127.
- **Diagnosis** — The bootloader and App A share one RTT control block in SRAM4. Each called `SEGGER_RTT_Init()`, resetting the read and write offsets and causing the viewer to read stale data.
- **Fix** — Both images now call [Debug_RttInit()](Common/Debug/debug.c). `Debug_IsRttInitialized()` checks the RTT identifier, channel counts, and the addresses, capacities and read/write offsets of the channel 0 buffers. If the control block is valid, the code preserves both offsets. Otherwise, it initializes the block and checks it again.

## Build and On-Board Verification

Run `make -C Makefile/CM7` from this directory. Open the same directory in VS Code and select [CabinetGuard - Flash CM7, Debug CM7](.vscode/launch.json). Pressing F5 flashes the existing `Makefile/CM7/build/STM32H757XIH6_CM7.elf` without rebuilding it.

After flashing both CM7 images and resetting the board, the messages appeared in the expected order. The burst of old records and garbled text did not recur.

```text
Bootloader: Jumping to App A...
CM7 Bootloader jumped to App A successfully.
[5.000] System Running...
[10.000] System Running...
```

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
