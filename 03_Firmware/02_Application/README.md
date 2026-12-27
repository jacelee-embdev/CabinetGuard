[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · Interrupt Handoff and FreeRTOS Startup in CM7 App A

The [bootloader](../01_Bootloader/README.md) starts [CabinetGuard](../../README.md) CM7 App A at `0x08020000`.

## Key Changes and Implementation Steps

Compared with V0.8.2 (`009-bootloader-ota`), the application adds a dual-bank flash driver, A/B slot management for both cores, CRC checks and a firmware writer that accepts image data in packets.

### 1. Internal Flash Driver · [bsp_flash.h](CM7/BSP/Flash/bsp_flash.h)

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

### 2. A/B Slot Management for Both Cores · [flash_partition.h](Common/FlashPartition/flash_partition.h)

The partition manager identifies slots A and B and validates their startup vectors.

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

### 3. CRC Middleware · [crc.h](Middlewares_User/CRC/crc.h)

Use `Calculate` for a complete buffer and `Update` to continue a calculation across fragments. Firmware images use CRC-32/ISO-HDLC.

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

### 4. Firmware Writer for OTA Updates · [firmware_writer.h](CM7/OTA/firmware_writer.h)

CM7 buffers the first 32 bytes in RAM and writes the startup vectors to flash only after verifying the CRC32 of the entire image.

#### 4.1 Key Data Types

The image descriptor identifies the target and expected image. The status code reports the result of a write operation.

```c
typedef struct firmware_image
{
    flash_core_t       core;  /* Target core                                  */
    flash_slot_t       slot;  /* Target slot                                  */
    uint32_t     size_bytes;  /* Image bytes, excluding padding               */
    uint32_t          crc32;  /* Expected CRC32 of the full image             */
} firmware_image_t;

typedef enum firmware_writer_status
{
    FIRMWARE_WRITER_OK              =   0,  /* Success                        */
    FIRMWARE_WRITER_ERROR_ARGUMENT  =  -1,  /* Invalid argument               */
    FIRMWARE_WRITER_ERROR_STATE     =  -2,  /* Invalid session state          */
    FIRMWARE_WRITER_ERROR_PROTECTED =  -3,  /* Protected slot                 */
    FIRMWARE_WRITER_ERROR_SIZE      =  -4,  /* Invalid image or packet size   */
    FIRMWARE_WRITER_ERROR_OFFSET    =  -5,  /* Noncontiguous offset           */
    FIRMWARE_WRITER_ERROR_ERASE     =  -6,  /* Erase failed                   */
    FIRMWARE_WRITER_ERROR_WRITE     =  -7,  /* Write failed                   */
    FIRMWARE_WRITER_ERROR_READ      =  -8,  /* Readback failed                */
    FIRMWARE_WRITER_ERROR_VECTORS   =  -9,  /* Invalid startup vectors        */
    FIRMWARE_WRITER_ERROR_CRC       = -10,  /* CRC32 mismatch                 */
} firmware_writer_status_t;
```

#### 4.2 Public API

```c
/**
 * Validate the target, erase the inactive slot and start a write session.
 *
 * 1. Check that the writer is idle and the image descriptor pointer is valid.
 * 2. Look up the target slot. The image must fit in the slot and include a
 *    complete vector table and at least 2 bytes of code.
 * 3. Identify the running CM7 slot. Use the running argument to check that the
 *    target slot is inactive. For CM7 updates, also check that the supplied
 *    slot matches the one identified locally.
 * 4. Call Flash_EraseSectors() to erase every sector in the target slot.
 * 5. After a successful erase, save the image and slot descriptors and reset
 *    the received byte count to zero.
 */
firmware_writer_status_t FirmwareWriter_Begin(
                                    const firmware_image_t * const      p_image,
                                    flash_slot_t                        running
                                                                              );

/**
 * Accept consecutive packets and write their data to the target slot.
 *
 * 1. Check that a session is open and the packet data pointer is valid.
 * 2. Require the offset to match the received byte count. Reject empty packets
 *    and packets that exceed the remaining image length.
 * 3. Assemble 32-byte flash words across packet boundaries.
 *    3.1 Use the received byte count to locate the current word and the offset
 *        within it.
 *    3.2 Buffer the data and advance the count. If the word is incomplete, wait
 *        for the next packet unless the image ends here.
 *    3.3 Keep the first 32 bytes in RAM. Validate the startup vectors and check
 *        that the reset handler lies within the image.
 *    3.4 Call Flash_Write() for subsequent words. The driver pads the final
 *        word if it contains fewer than 32 bytes.
 *    Call FirmwareWriter_Abort() if vector validation or programming fails.
 */
firmware_writer_status_t FirmwareWriter_Write(
                                    uint32_t                             offset,
                                    const uint8_t * const                p_data,
                                    uint32_t                             length
                                                                              );

/**
 * Verify the complete image before writing the first 32 bytes.
 *
 * 1. Check that a session is open and the received byte count matches the
 *    declared image length.
 * 2. Compute the CRC32 of the first 32 bytes held in RAM.
 * 3. Call Flash_Read() to read back up to 128 bytes at a time. Update the CRC32
 *    with each block, excluding any trailing padding.
 * 4. Compare the result with the expected CRC32. On a mismatch, abort the
 *    session and leave the first 32 bytes erased.
 * 5. On success, call Flash_Write() to write the first 32 bytes. Close the
 *    session and return the write result.
 */
firmware_writer_status_t FirmwareWriter_Finish(void);

/**
 * End the session. Written data remains in flash until the next call to
 * FirmwareWriter_Begin() erases that slot.
 *
 * 1. Clear the target slot pointer and reset the received byte count to zero.
 */
void FirmwareWriter_Abort(void);
```

## Build and On-Board Verification

Run `make -C Makefile/CM7` from this directory, then select [Flash CM7, Debug CM7](.vscode/launch.json) in VS Code. F5 flashes the existing binary without rebuilding it.

> **Testing is disabled by default.** Triggering the `FLASH_TEST=1` build through J-Link erases CM7 slot B. Back up the slot before running the test.

During the board test, J-Link loaded the image into RAM. App A wrote it to slot B (`0x080A0000`) in packets. The data read back from flash matched the image byte for byte. Tests passed for writes across sector boundaries, bounds checks, rejection of invalid images and retries after an abort. Testing did not cover network updates, CM4 updates or booting from slot B.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
