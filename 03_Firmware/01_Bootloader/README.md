[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · Validating and Booting CM7 App A

The [CabinetGuard](../../README.md) bootloader runs on the Cortex-M7 (CM7) without an operating system. It validates the startup vectors and always boots [App A](../02_Application/README.md). Trial boots and rollback are not yet supported.

## Key Changes and Implementation Steps

Since V0.8.3 (`009-bootloader-ota`), the bootloader has added a BL24C16F EEPROM driver to support persistent boot records for both cores in a future release. STM32CubeMX generated [i2c.c](CM7/Core/Src/i2c.c) and [i2c.h](CM7/Core/Inc/i2c.h) from the I2C4 configuration.

### 1. EEPROM Driver · [bsp_eeprom.h](CM7/04_BSP/EEPROM/bsp_eeprom.h)

The driver uses the STM32 HAL to access the 2 KB BL24C16F. It supports device probing, reads across blocks, writes across pages, ACK polling, bus recovery and retries.

#### 1.1 Key Data Type

`eeprom_status_t` reports the result of an EEPROM operation.

```c
typedef enum eeprom_status
{
    BSP_EEPROM_OK               =  0,  /* Success or ready state.             */
    BSP_EEPROM_NOT_READY        = -1,  /* I2C4 or EEPROM not initialized.     */
    BSP_EEPROM_ARGUMENT         = -2,  /* Invalid buffer or zero length.      */
    BSP_EEPROM_RANGE            = -3,  /* Byte range outside the device.      */
    BSP_EEPROM_PROBE_FAILED     = -4,  /* Initial probe failed.               */
    BSP_EEPROM_RECOVERY_FAILED  = -5,  /* Bus recovery failed.                */
    BSP_EEPROM_BUSY             = -6,  /* I2C4 busy on retry.                 */
    BSP_EEPROM_TIMEOUT          = -7,  /* Transfer or ACK poll timed out.     */
    BSP_EEPROM_READ_FAILED      = -8,  /* Read failed on retry.               */
    BSP_EEPROM_WRITE_FAILED     = -9,  /* Write failed on retry.              */
    BSP_EEPROM_CONTEXT          = -10, /* Unsafe calling context.             */
    BSP_EEPROM_MUTEX_CREATE     = -11, /* Failed to create the mutex.         */
    BSP_EEPROM_MUTEX_TAKE       = -12, /* Failed to take the mutex.           */
    BSP_EEPROM_MUTEX_GIVE       = -13, /* Failed to release the mutex.        */
} eeprom_status_t;
```

#### 1.2 Public API

```c
/**
 * Initialize the EEPROM driver.
 *
 * 1. Check that the caller can access the EEPROM.
 * 2. Clear the cached ready state and check the I2C4 handle.
 * 3. Probe the device with HAL_I2C_IsDeviceReady() up to three times.
 * 4. Cache a successful ACK and return the initialization result.
 */
eeprom_status_t EEPROM_Init(void);

/**
 * Query the cached driver state.
 *
 * 1. Check that the caller can access the EEPROM.
 * 2. Return the cached state without starting an I2C transaction.
 */
eeprom_status_t EEPROM_IsReady(void);

/**
 * Recover the I2C4 bus and probe the EEPROM again.
 *
 * 1. Clear the cached ready state and check the I2C4 handle.
 * 2. Deinitialize I2C4 with HAL_I2C_DeInit().
 * 3. Reinitialize I2C4 with MX_I2C4_Init().
 * 4. Call EEPROM_Probe() to probe the device and update the cached state.
 * 5. Retry recovery once if the first attempt fails.
 */
eeprom_status_t EEPROM_Recover(void);

/**
 * Read consecutive bytes from the specified EEPROM address.
 *
 * 1. Check readiness, the buffer, the starting address and the length.
 * 2. Calculate the device address and the offset within the block.
 * 3. Split the request at 256-byte block boundaries.
 * 4. Read each fragment with HAL_I2C_Mem_Read().
 * 5. On a bus error, recover I2C4. If recovery succeeds, retry the entire
 *    read once from the starting address.
 */
eeprom_status_t EEPROM_Read(
                                    const uint16_t                      address,
                                    uint8_t * const                      p_data,
                                    const size_t                         length
                                                                              );

/**
 * Write consecutive bytes starting at the specified EEPROM address.
 *
 * 1. Check readiness, the buffer, the starting address and the length.
 * 2. Calculate the device address and the offset within the block.
 * 3. Split the request at 16-byte page boundaries.
 * 4. Write each fragment with HAL_I2C_Mem_Write().
 * 5. Poll for an ACK after each write until the internal write cycle ends.
 * 6. On a bus error, recover I2C4. If recovery succeeds, retry the entire
 *    write once from the starting address.
 */
eeprom_status_t EEPROM_Write(
                                    const uint16_t                      address,
                                    const uint8_t * const                p_data,
                                    const size_t                         length
                                                                              );
```

## Debugging Tips

The bootloader and App A share the RTT control block at `0x38000000` in SRAM4. To prevent old log records from reappearing after a reset, `Debug_RttInit()` reinitializes the block only if it is invalid.

## Build and On-Board Verification

Run `make -C Makefile/CM7` from this directory, then select [Flash CM7, Debug CM7](.vscode/launch.json) in VS Code. F5 flashes the existing binary without rebuilding it.

After a board reset, CM7 booted from `0x08000000` and jumped to App A at `0x08020000`. App A started FreeRTOS and logged `System Running...` every 5 seconds.

The EEPROM driver builds successfully for the bare-metal bootloader. Standalone verification on the board is still pending.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
