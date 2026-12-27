[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · Interrupt Handoff and FreeRTOS Startup in CM7 App A

The [bootloader](../01_Bootloader/README.md) starts [CabinetGuard](../../README.md) CM7 App A at `0x08020000`.

## Key Changes and Implementation Steps

Since V0.8.3 (`009-bootloader-ota`), the application has added I2C4 support through the STM32CubeMX-generated [i2c.c](CM7/Core/Src/i2c.c) and [i2c.h](CM7/Core/Inc/i2c.h) files, along with a BL24C16F EEPROM driver that serializes access across FreeRTOS tasks.

### 1. EEPROM Driver · [bsp_eeprom.h](CM7/BSP/EEPROM/bsp_eeprom.h)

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
 * 1. Call EEPROM_Lock() to obtain exclusive access.
 * 2. Clear the ready state and check the I2C4 handle.
 * 3. Probe the device with HAL_I2C_IsDeviceReady() up to three times.
 * 4. Mark the device ready when it acknowledges its address.
 * 5. Call EEPROM_Unlock() to release access.
 */
eeprom_status_t EEPROM_Init(void);

/**
 * Check whether the driver is ready.
 *
 * 1. Call EEPROM_Lock() to obtain exclusive access.
 * 2. Read the cached state without initiating an I2C transaction.
 * 3. Call EEPROM_Unlock() to release access and return the result.
 */
eeprom_status_t EEPROM_IsReady(void);

/**
 * Recover the I2C4 bus and probe the EEPROM again.
 *
 * 1. Call EEPROM_Lock() to obtain exclusive access.
 * 2. Clear the cached ready state and check the I2C4 handle.
 * 3. Deinitialize I2C4 with HAL_I2C_DeInit().
 * 4. Reinitialize I2C4 with MX_I2C4_Init().
 * 5. Probe with EEPROM_Probe(). Allow up to two recovery attempts.
 * 6. Call EEPROM_Unlock() to release access.
 */
eeprom_status_t EEPROM_Recover(void);

/**
 * Read consecutive bytes from the specified EEPROM address.
 *
 * 1. Call EEPROM_Lock() to obtain exclusive access.
 * 2. Check readiness, the buffer, the starting address and the length.
 * 3. Calculate the device address and the offset within the block.
 * 4. Split the request at 256-byte block boundaries.
 * 5. Read each fragment with HAL_I2C_Mem_Read().
 * 6. On a bus error, recover I2C4. If recovery succeeds, retry the entire
 *    read once from the starting address.
 * 7. Call EEPROM_Unlock() to release access.
 */
eeprom_status_t EEPROM_Read(
                                    const uint16_t                      address,
                                    uint8_t * const                      p_data,
                                    const size_t                         length
                                                                              );

/**
 * Write consecutive bytes starting at the specified EEPROM address.
 *
 * 1. Call EEPROM_Lock() to obtain exclusive access.
 * 2. Check readiness, the buffer, the starting address and the length.
 * 3. Calculate the device address and the offset within the block.
 * 4. Split the request at 16-byte page boundaries.
 * 5. Write each fragment with HAL_I2C_Mem_Write().
 * 6. Poll for an ACK after each write until the internal write cycle ends.
 * 7. On a bus error, recover I2C4. If recovery succeeds, retry the entire
 *    write once from the starting address.
 * 8. Call EEPROM_Unlock() to release access.
 */
eeprom_status_t EEPROM_Write(
                                    const uint16_t                      address,
                                    const uint8_t * const                p_data,
                                    const size_t                         length
                                                                              );
```

#### 1.3 FreeRTOS Mutual Exclusion

The bootloader and application use identical driver sources. The application enables `EEPROM_RTOS_ENABLE` in the [CM7 Makefile](Makefile/CM7/Makefile). Call `EEPROM_Init()` once during startup. The first access after the scheduler starts creates a statically allocated mutex.

While the scheduler runs, [bsp_eeprom.c](CM7/BSP/EEPROM/bsp_eeprom.c) holds the mutex for the entire read or write, including all fragments, write completion polling, bus recovery and retries.

```c
/**
 * Create a statically allocated mutex.
 *
 * 1. Check the handle in a critical section. If it exists, exit and succeed.
 * 2. If another task is creating it, exit and wait one tick before retrying.
 * 3. Mark creation in progress and exit the critical section.
 * 4. Call xSemaphoreCreateMutexStatic() to create the mutex.
 * 5. Store the handle and clear the creation flag in a critical section.
 */
static eeprom_status_t EEPROM_CreateMutex(void);

/**
 * Obtain exclusive access.
 *
 * 1. Reject calls from an ISR or with interrupts masked.
 * 2. Query the scheduler state with xTaskGetSchedulerState().
 * 3. Allow direct access before scheduling and reject it during suspension.
 * 4. When scheduling is active, call EEPROM_CreateMutex() to set up the mutex.
 * 5. Take the mutex with xSemaphoreTake().
 */
static eeprom_status_t EEPROM_Lock(void);

/**
 * Release exclusive access.
 *
 * 1. If the handle exists, release the mutex with xSemaphoreGive().
 * 2. Report a release failure or return the original operation result.
 */
static eeprom_status_t EEPROM_Unlock(const eeprom_status_t result);
```

## Build and On-Board Verification

Run `make -C Makefile/CM7` from this directory, then select [Flash CM7, Debug CM7](.vscode/launch.json) in VS Code. F5 flashes the existing binary without rebuilding it.

The EEPROM driver passed the following checks on the board.

| Check | Result |
| --- | --- |
| Device probe and first-byte read/write before scheduler startup | Passed |
| Read/write verification across all 2 KB with a pattern and its inverse | Passed |
| Transfers across page and block boundaries and access to the last byte | Passed |
| Argument, address range and calling context checks | Passed |
| I2C4 bus recovery and data retention | Passed |
| Concurrent reads and writes by two FreeRTOS tasks | Passed |

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
