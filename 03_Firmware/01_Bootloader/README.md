[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · Validating and Booting CM7 App A

The **[CabinetGuard](../../README.md) bootloader** runs on the Cortex-M7 (CM7) without an operating system. After reset, it checks the startup vectors and boots [App A](../02_Application/README.md). Full-image verification, A/B slot selection and rollback are still pending.

## Key Changes and Implementation Steps

Compared with V0.8.1 (`009-bootloader-ota`), CM7 now attempts to boot App A before entering the main loop.

### 1. Start the boot sequence in [main.c](CM7/Core/Src/main.c)

1. Comment out `DUAL_CORE_BOOT_SYNC_SEQUENCE` so CM7 skips both the wait for CM4 and the HSEM0 wake-up signal.
2. Call `__HAL_RCC_HSEM_CLK_ENABLE()` separately in the `SysInit` user code section. The Debug module still needs HSEM1 to serialize log output.
3. Call `Debug_RttInit()` to prepare RTT. Log the upcoming jump, then call `Bootloader_JumpToApp()`. If validation fails, log the error code and stay in the bootloader.

### 2. Implement the jump to App A

[boot_config.h](CM7/BSP/Bootloader/boot_config.h) defines the slot boundaries, initial stack pointer and handoff flag. [boot_jump.h](CM7/BSP/Bootloader/boot_jump.h) declares the public functions and error codes. [boot_jump.c](CM7/BSP/Bootloader/boot_jump.c) implements the four functions below.

**① `Bootloader_CheckContext()` — Check the execution context**

1. Check that `IPSR = 0` for Thread mode.
2. Check that `CONTROL.nPRIV = 0` for privileged execution.
3. Check that `CONTROL.SPSEL = 0` to confirm that the core uses the main stack pointer (MSP).

**② `Bootloader_CheckVectors()` — Validate the App A startup vectors**

1. Verify that the initial MSP in the first vector table entry matches the top of the stack at `0x20020000`.
2. Verify that the low bit of the reset vector in the second entry is 1, indicating Thumb state.
3. Clear the low bit for the address check. The `Reset_Handler` entry point must fall within `[0x08020298, 0x08080000)`, which excludes the vector table.

**③ `Bootloader_PrepareJump()` — Prepare the hardware for the handoff**

1. Stop SysTick. Reset TIM2 and USART1 if their clocks are enabled.
2. Disable all external interrupts in the NVIC and clear their pending bits. Clear the pending bits for SysTick and PendSV separately.
3. Disable the D-cache, I-cache and MPU if enabled.

**④ `Bootloader_JumpToApp()` — Transfer control to App A**

1. Call ① to check the execution context.
2. Read the vector table entries at `0x08020000` and `0x08020004` and pass them to ② for validation.
3. Mask interrupts with `__disable_irq()`, call ③, then clear `BASEPRI`, `FAULTMASK` and `CONTROL`.
4. Write `0xB00710AD` to SRAM4 at `0x3800F020` and point `VTOR` at the App A vector table. Execute `DSB` and `ISB`, then load the new stack pointer with `MSR MSP`. Immediately branch with `BX` using the original reset vector with its Thumb bit set. A successful jump never returns.

### 3. Limit the bootloader's flash region in the [CM7 linker script](Makefile/CM7/stm32h757xx_flash_CM7.ld)

Keep `ORIGIN = 0x08000000` and reduce `LENGTH` from `1024K` to `128K` to keep the bootloader out of the App A slot.

### 4. Update the [CM7 Makefile](Makefile/CM7/Makefile)

Add `../../CM7/BSP/Bootloader/boot_jump.c` to `C_SOURCES` and `-I../../CM7/BSP/Bootloader` to `C_INCLUDES`.

## Troubleshooting Old Logs and Garbled Output After Reset

- **Symptoms** — Logs looked normal before reset. In less than 1 second after reset, the viewer displayed garbled text and records with timestamps as high as 74 seconds. Normal output then resumed.
- **Diagnosis** — Records from `freertos.c:123` appeared at 1-second intervals. The current build logs every 5 seconds, so those records came from an earlier build. Both ELF files placed the RTT control block at `0x38000000`. The bootloader and App A each called `SEGGER_RTT_Init()`, resetting the shared read and write offsets twice.
- **Fix** — The [Debug module](Common/Debug/debug.c) now uses `Debug_IsRttInitialized()` to check the RTT identifier, channel counts, and the addresses, capacities and read/write offsets of the channel 0 buffers. `Debug_RttInit()` reuses a valid control block. If validation fails, it initializes the block and checks it again.

## Build and On-Board Verification

Run `make -C Makefile/CM7` from this directory. Open the same directory in VS Code and select [CabinetGuard - Flash CM7, Debug CM7](.vscode/launch.json). Pressing F5 flashes the existing `Makefile/CM7/build/STM32H757XIH6_CM7.elf` without rebuilding it.

Both CM7 images built successfully. After a board reset, the bootloader logged the upcoming jump, App A reported a successful start, and periodic logs followed every 5 seconds. The burst of old records and garbled text did not recur.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
