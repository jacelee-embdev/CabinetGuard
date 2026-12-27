[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · Validating and Booting CM7 App A

The [CabinetGuard](../../README.md) bootloader runs on the Cortex-M7 (CM7) without an operating system. It validates the startup vectors and always boots [App A](../02_Application/README.md). Trial boots and rollback are not yet supported.

## Key Changes and Implementation Steps

Compared with V0.8.2 (`009-bootloader-ota`), the bootloader adds a dual-bank flash driver, A/B slot management for both cores and CRC middleware. The flash layout and debug output now have separate configuration headers.

### 1. Internal Flash Driver · [bsp_flash.h](CM7/04_BSP/Flash/bsp_flash.h)

The driver reads, programs and erases sectors in both STM32H757 flash banks. At startup, the firmware copies the erase and programming routines into DTCM for execution. The driver checks for timeouts, verifies results by reading them back and protects critical regions.

#### 1.1 Key Data Types

`flash_status_t` reports the result of a flash operation.

```c
typedef enum flash_status
{
    BSP_FLASH_OK         =   0,  /* Success                                   */
    BSP_FLASH_ARGUMENT   =  -1,  /* Invalid argument                          */
    BSP_FLASH_RANGE      =  -2,  /* Out of bounds or spans banks              */
    BSP_FLASH_ALIGNMENT  =  -3,  /* Address not 32-byte aligned               */
    BSP_FLASH_PROTECTED  =  -4,  /* Protected region                          */
    BSP_FLASH_BUSY       =  -5,  /* Driver or controller busy                 */
    BSP_FLASH_CONTEXT    =  -6,  /* Invalid context, DWT or bank mapping      */
    BSP_FLASH_LOCK       =  -7,  /* Unlock or lock failed                     */
    BSP_FLASH_TIMEOUT    =  -8,  /* Operation timed out                       */
    BSP_FLASH_HARDWARE   =  -9,  /* Controller error                          */
    BSP_FLASH_NOT_ERASED = -10,  /* Target not erased                         */
    BSP_FLASH_VERIFY     = -11,  /* Readback mismatch                         */
} flash_status_t;
```

#### 1.2 Public API

```c
/**
 * Erase consecutive sectors in one bank, including both endpoints.
 *
 * 1. Check the bank and sector numbers and the order of the endpoints.
 * 2. Compute the start address and total length. Reject any range that extends
 *    outside the bank or overlaps a protected region.
 * 3. Call Flash_Begin() to acquire the driver.
 * 4. Call Flash_Execute() for each sector. Read back the entire sector and
 *    verify that every byte is 0xFF. Stop on the first erase or verification
 *    failure.
 * 5. Call Flash_End() to release the driver and return the result.
 */
flash_status_t Flash_EraseSectors(
                                    uint32_t                               bank,
                                    uint32_t                       first_sector,
                                    uint32_t                        last_sector
                                                                              );

/**
 * Write the requested number of bytes to internal flash.
 *
 * 1. Reject a null source pointer or a start address that is not 32-byte
 *    aligned.
 * 2. Reject zero length and any range that crosses a bank boundary, falls
 *    outside flash or overlaps a protected region.
 * 3. Check for overlap between the source and the destination, including any
 *    padding at the end of the destination.
 * 4. Call Flash_Begin() to acquire the driver.
 * 5. Call Flash_WriteWord() for each 32-byte word. Check that the destination
 *    is erased and pad the last word with 0xFF if needed. Skip words containing
 *    only 0xFF. Program each remaining word and read it back to verify the
 *    result.
 * 6. Call Flash_End() to release the driver and return the result.
 */
flash_status_t Flash_Write(
                                    uint32_t                            address,
                                    const uint8_t * const                p_data,
                                    uint32_t                             length
                                                                              );

/**
 * Copy the requested number of bytes from internal flash to RAM.
 *
 * 1. Reject a null destination pointer or one that points into internal flash.
 * 2. Reject zero length and reads that extend outside flash or span two banks.
 * 3. Call Flash_Begin() to acquire the driver.
 * 4. Copy one byte at a time from the start address to the buffer. The address
 *    need not be 32-byte aligned.
 * 5. Call Flash_End() to release the driver and return success.
 */
flash_status_t Flash_Read(
                                    uint32_t                            address,
                                    uint8_t * const                      p_data,
                                    uint32_t                             length
                                                                              );
```

### 2. A/B Slot Management for Both Cores · [flash_partition.h](CM7/01_APP/FlashPartition/flash_partition.h)

At startup, the bootloader checks the initial stack pointer and reset vector of CM7 App A. This check does not verify the CRC of the entire image.

#### 2.1 Key Data Types

`flash_partition_t` describes one application slot.

```c
typedef enum flash_core
{
    FLASH_CORE_CM7 = 7,  /* CM7, bank 1                                       */
    FLASH_CORE_CM4 = 4,  /* CM4, bank 2                                       */
} flash_core_t;

typedef enum flash_slot
{
    FLASH_SLOT_A       =    0,  /* Slot A                                     */
    FLASH_SLOT_B       =    1,  /* Slot B                                     */
    FLASH_SLOT_INVALID = 0xFF,  /* Invalid slot                               */
} flash_slot_t;

typedef enum flash_partition_status
{
    FLASH_PARTITION_OK          =  0,  /* Valid vectors                       */
    FLASH_PARTITION_ERROR_SLOT  = -1,  /* Invalid core or slot                */
    FLASH_PARTITION_ERROR_MSP   = -2,  /* Initial stack pointer mismatch      */
    FLASH_PARTITION_ERROR_RESET = -3,  /* Invalid reset entry or Thumb bit    */
} flash_partition_status_t;

typedef struct flash_partition
{
    uint32_t               base;  /* Vector table base address                */
    uint32_t         size_bytes;  /* Size in bytes, including vector table    */
    uint32_t        initial_msp;  /* Expected initial stack pointer           */
    uint32_t               bank;  /* Bank number                              */
    uint32_t       first_sector;  /* First sector (inclusive)                 */
    uint32_t        last_sector;  /* Last sector (inclusive)                  */
} flash_partition_t;
```

#### 2.2 Public API

```c
/**
 * Look up the read-only descriptor for a core and slot.
 *
 * 1. Return NULL unless the slot is A or B.
 * 2. Select the CM7 or CM4 table and return a pointer to the slot descriptor.
 *    Return NULL for an unknown core.
 */
const flash_partition_t *FlashPartition_GetInfo(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot
                                                                              );

/**
 * Find the slot that contains a flash address on the specified core.
 *
 * 1. Call FlashPartition_GetInfo() for slots A and B on that core.
 * 2. Check the address against each slot's base and size in turn. Return the
 *    first matching slot.
 * 3. Return FLASH_SLOT_INVALID if neither slot contains the address.
 */
flash_slot_t FlashPartition_SlotFromAddress(
                                    flash_core_t                           core,
                                    uint32_t                            address
                                                                              );

/**
 * Identify the application slot running on the local core.
 *
 * 1. Use the link address of the local vector table, g_pfnVectors, to look up
 *    the slot and its descriptor.
 * 2. Return the slot only if the address equals its base. Otherwise, return
 *    FLASH_SLOT_INVALID.
 */
flash_slot_t FlashPartition_RunningSlot(void);

/**
 * Find the inactive slot from the supplied running slot.
 *
 * 1. Return B if A is running, or A if B is running.
 * 2. Return FLASH_SLOT_INVALID if the running slot is unknown.
 */
flash_slot_t FlashPartition_InactiveSlot(flash_slot_t running);

/**
 * Validate the initial stack pointer and reset vector supplied by the caller.
 *
 * 1. Look up the core and slot. Reject an invalid combination.
 * 2. Call FlashPartition_Validate() to check the initial stack pointer and
 *    Thumb bit. The reset handler must lie after the vector table and within
 *    the slot.
 */
flash_partition_status_t FlashPartition_CheckVectors(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot,
                                    uint32_t                                msp,
                                    uint32_t                              reset
                                                                              );

/**
 * Read and validate the startup vectors directly from a slot.
 *
 * 1. Look up the slot and confirm it is valid before accessing flash.
 * 2. Read the initial stack pointer and reset vector from the first two entries
 *    of the vector table at the slot base.
 * 3. Call FlashPartition_Validate() to check the stack pointer, Thumb bit and
 *    reset handler address.
 */
flash_partition_status_t FlashPartition_CheckSlot(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot
                                                                              );
```

### 3. CRC Middleware · [crc.h](CM7/03_Middlewares_User/CRC/crc.h)

Use `Calculate` for a complete buffer and `Update` to continue a calculation across fragments.

#### 3.1 Key Data Types

Each function returns a `crc_status_t` and writes the checksum through `p_crc`.

```c
typedef enum crc_status
{
    CRC_STATUS_OK       =  0,  /* Success                                     */
    CRC_STATUS_ARGUMENT = -1,  /* Invalid input or output pointer             */
} crc_status_t;
```

#### 3.2 Public API

```c
/**
 * Compute the CRC-16/CCITT-FALSE checksum of the entire buffer.
 *
 * 1. Check p_crc. If length is nonzero, also check p_data.
 * 2. Start with 0xFFFF and call CRC_Update16CcittFalse() on the entire buffer.
 * 3. On success, store the checksum in *p_crc.
 */
crc_status_t CRC_Calculate16CcittFalse(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

/**
 * Update the CRC-16/CCITT-FALSE checksum with the next fragment.
 *
 * 1. Check p_crc. If length is nonzero, also check p_data.
 * 2. Read the previous checksum from *p_crc. Use 0xFFFF for the first fragment.
 * 3. Process each byte most significant bit first using polynomial 0x1021.
 * 4. Store the updated checksum in *p_crc for the next fragment.
 */
crc_status_t CRC_Update16CcittFalse(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

/**
 * Compute the CRC-16/MODBUS checksum of the entire buffer.
 *
 * 1. Check p_crc. If length is nonzero, also check p_data.
 * 2. Start with 0xFFFF and call CRC_Update16Modbus() on the entire buffer.
 * 3. On success, store the checksum in *p_crc.
 */
crc_status_t CRC_Calculate16Modbus(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

/**
 * Update the CRC-16/MODBUS checksum with the next fragment.
 *
 * 1. Check p_crc. If length is nonzero, also check p_data.
 * 2. Read the previous checksum from *p_crc. Use 0xFFFF for the first fragment.
 * 3. Process each byte least significant bit first using the reflected
 *    polynomial 0xA001.
 * 4. Store the updated checksum in *p_crc for the next fragment.
 */
crc_status_t CRC_Update16Modbus(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

/**
 * Compute the CRC-32/ISO-HDLC checksum of the entire buffer.
 *
 * 1. Check p_crc. If length is nonzero, also check p_data.
 * 2. Set the empty-message checksum to 0 and call CRC_Update32IsoHdlc() on the
 *    entire buffer.
 * 3. On success, store the checksum in *p_crc.
 */
crc_status_t CRC_Calculate32IsoHdlc(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint32_t * const                      p_crc
                                                                              );

/**
 * Update the CRC-32/ISO-HDLC checksum with the next fragment.
 *
 * 1. Check p_crc. If length is nonzero, also check p_data.
 * 2. Invert *p_crc to recover the internal state. Pass 0 as the checksum for
 *    the first fragment.
 * 3. Process each byte least significant bit first using the reflected
 *    polynomial 0xEDB88320.
 * 4. Invert the result and store it in *p_crc for the next fragment.
 */
crc_status_t CRC_Update32IsoHdlc(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint32_t * const                      p_crc
                                                                              );
```

### 4. Flash Partition Layout · [flash_layout.h](CM7/02_System/Config/flash_layout.h)

In each bank, sector 0 holds the fixed entry point. Slot A occupies sectors 1–3 and slot B occupies sectors 5–7. Sector 4 is reserved.

#### 4.1 Key Macros

```c
#define FLASH_PARTITION_SECTOR_BYTES (128U * 1024U)    /* Sector size         */
/* Capacity of one slot */
#define FLASH_PARTITION_SLOT_BYTES   (3U * FLASH_PARTITION_SECTOR_BYTES)

#define FLASH_CM7_BOOT_BASE          (0x08000000U)     /* CM7 boot entry      */
#define FLASH_CM7_APP_A_BASE         (0x08020000U)     /* CM7 slot A          */
#define FLASH_CM7_RESERVE_BASE       (0x08080000U)     /* CM7 reserved        */
#define FLASH_CM7_APP_B_BASE         (0x080A0000U)     /* CM7 slot B          */
#define FLASH_CM7_INITIAL_MSP        (0x20020000U)     /* CM7 initial MSP     */

#define FLASH_CM4_STUB_BASE          (0x08100000U)     /* CM4 stub entry      */
#define FLASH_CM4_APP_A_BASE         (0x08120000U)     /* CM4 slot A          */
#define FLASH_CM4_RESERVE_BASE       (0x08180000U)     /* CM4 reserved        */
#define FLASH_CM4_APP_B_BASE         (0x081A0000U)     /* CM4 slot B          */
#define FLASH_CM4_INITIAL_MSP        (0x10048000U)     /* CM4 initial MSP     */
```

### 5. Debug Output Configuration · [debug_config.h](CM7/03_Middlewares_User/Port/Debug/debug_config.h)

Debug and EasyLogger share a logging switch. Both use RTT by default.

#### 5.1 Key Macros

```c
#define DEBUG_HSEM_ID     (1U)              /* Output lock on HSEM1           */
#define DEBUG_OUTPUT_UART (0U)              /* USART1 serial output           */
#define DEBUG_OUTPUT_RTT  (1U)              /* RTT channel 0                  */

#ifndef DEBUG_OUTPUT_MODE
#define DEBUG_OUTPUT_MODE DEBUG_OUTPUT_RTT  /* Default output mode            */
#endif

#ifndef DEBUG_LOG_ENABLE
#define DEBUG_LOG_ENABLE  (1U)              /* Logging enabled by default     */
#endif
```

## Debugging Tips

The bootloader and App A share the RTT control block at `0x38000000` in SRAM4. To prevent old log records from reappearing after a reset, `Debug_RttInit()` reinitializes the block only if it is invalid.

## Build and On-Board Verification

Run `make -C Makefile/CM7` from this directory, then select [Flash CM7, Debug CM7](.vscode/launch.json) in VS Code. F5 flashes the existing binary without rebuilding it.

After a board reset, CM7 booted from `0x08000000` and jumped to App A at `0x08020000`. App A started FreeRTOS and logged `System Running...` every 5 seconds. CM4 remains configured to wait on HSEM0.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
