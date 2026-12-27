/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file flash_partition.h
 *
 * @par dependencies
 * - stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief CabinetGuard V0.8.1 internal Flash layout for CM7 and CM4.
 *
 * Processing flow:
 *
 * Resolve a core and an application slot before using any address. In each
 * bank, sector 0 is the fixed boot entry and sector 4 stays reserved.
 * A spans sectors 1..3 and B spans sectors 5..7. Neither slot is writable
 * merely because its address is valid.
 *
 * @version v0.8.3 2026-12-25
 *
 * @note 1 tab == 4 spaces! Slot indices match the EEPROM array indices.
 *
 ******************************************************************************/

#ifndef __FLASH_PARTITION_H__
#define __FLASH_PARTITION_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define FLASH_PARTITION_SECTOR_BYTES (128U * 1024U)   /* Physical erase unit. */

/* Each application slot spans three consecutive erase sectors. */
#define FLASH_PARTITION_SLOT_BYTES   (3U * FLASH_PARTITION_SECTOR_BYTES)

#define FLASH_CM7_BOOT_BASE          (0x08000000U)  /* Bootloader entry.      */
#define FLASH_CM7_APP_A_BASE         (0x08020000U)  /* App A vectors.         */
#define FLASH_CM7_RESERVE_BASE       (0x08080000U)  /* Reserved sector 4.     */
#define FLASH_CM7_APP_B_BASE         (0x080A0000U)  /* App B vectors.         */
#define FLASH_CM7_INITIAL_MSP        (0x20020000U)  /* DTCM stack top.        */

#define FLASH_CM4_STUB_BASE          (0x08100000U)  /* CM4 stub vectors.      */
#define FLASH_CM4_APP_A_BASE         (0x08120000U)  /* App A vectors.         */
#define FLASH_CM4_RESERVE_BASE       (0x08180000U)  /* Reserved sector 4.     */
#define FLASH_CM4_APP_B_BASE         (0x081A0000U)  /* App B vectors.         */
#define FLASH_CM4_INITIAL_MSP        (0x10048000U)  /* CM4 stack top.         */

typedef enum flash_core
{
    FLASH_CORE_CM7 = 7,             /* Cortex-M7 on Bank 1.                   */
    FLASH_CORE_CM4 = 4,             /* Cortex-M4 on Bank 2.                   */
} flash_core_t;  /* Target processor */

typedef enum flash_slot
{
    FLASH_SLOT_A       =    0,      /* First application slot.                */
    FLASH_SLOT_B       =    1,      /* Second application slot.               */
    FLASH_SLOT_INVALID = 0xFF,      /* Unknown or non-application address.    */
} flash_slot_t;  /* Application slot index */

typedef enum flash_partition_status
{
    FLASH_PARTITION_OK          =  0,     /* Both vector words are valid.     */
    FLASH_PARTITION_ERROR_SLOT  = -1,     /* Invalid core or slot.            */
    FLASH_PARTITION_ERROR_MSP   = -2,     /* Wrong initial stack pointer.     */
    FLASH_PARTITION_ERROR_RESET = -3,     /* Bad reset entry or Thumb bit.    */
} flash_partition_status_t;  /* Vector validation result */

typedef struct flash_partition
{
    uint32_t               base;  /* Vector table and first byte of the slot. */
    uint32_t         size_bytes;  /* Capacity including the vector table.     */
    uint32_t        initial_msp;  /* Exact stack top for the target core.     */
    uint32_t               bank;  /* Physical Flash bank (1 or 2).            */
    uint32_t       first_sector;  /* Inclusive, relative to the bank.         */
    uint32_t        last_sector;  /* Inclusive, relative to the bank.         */
} flash_partition_t;  /* Physical layout of one application slot */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Look up the immutable descriptor for an application slot.
 *
 * @param[in] core : Target core, FLASH_CORE_CM7 or FLASH_CORE_CM4.
 * @param[in] slot : Application slot A or B on that core.
 *
 * @return const flash_partition_t * : Static slot descriptor.
 * @retval NULL The core or slot is unknown.
 *
 * @note The descriptor describes the layout only. The caller must check that
 *       the target is safe to erase.
 */
const flash_partition_t *FlashPartition_GetInfo(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot
                                                                              );

/**
 * @brief Map a byte address to an application slot on the selected core.
 *
 * @param[in] core    : Target core, FLASH_CORE_CM7 or FLASH_CORE_CM4.
 * @param[in] address : Absolute byte address to classify.
 *
 * @return flash_slot_t : Slot containing the address.
 * @retval FLASH_SLOT_A       The address lies in A.
 * @retval FLASH_SLOT_B       The address lies in B.
 * @retval FLASH_SLOT_INVALID Unknown core or address outside both slots.
 *
 * @note Each interval includes its base and excludes its upper bound. Boot,
 *       stub and reserved sectors never match.
 */
flash_slot_t FlashPartition_SlotFromAddress(
                                    flash_core_t                           core,
                                    uint32_t                            address
                                                                              );

/**
 * @brief Identify the local image from the linked vector table address.
 *
 * @return flash_slot_t : Local application slot.
 * @retval FLASH_SLOT_A       The local vector table starts at A.
 * @retval FLASH_SLOT_B       The local vector table starts at B.
 * @retval FLASH_SLOT_INVALID Boot, stub or an unexpected link address.
 *
 * @note This uses the startup symbol, independent of VTOR relocation. The peer
 *       core must report its own running slot.
 */
flash_slot_t FlashPartition_RunningSlot(void);

/**
 * @brief Find the opposite slot for a known running application.
 *
 * @param[in] running : Confirmed running slot of the target core.
 *
 * @return flash_slot_t : Candidate for an update.
 * @retval FLASH_SLOT_A       B is running.
 * @retval FLASH_SLOT_B       A is running.
 * @retval FLASH_SLOT_INVALID No running slot could be established.
 *
 * @note Boot policy must still protect any confirmed rollback image.
 */
flash_slot_t FlashPartition_InactiveSlot(flash_slot_t running);

/**
 * @brief Check two supplied vector words without reading target Flash.
 *
 * @param[in] core  : Target core, FLASH_CORE_CM7 or FLASH_CORE_CM4.
 * @param[in] slot  : Application slot A or B on that core.
 * @param[in] msp   : Initial stack pointer from vector word zero.
 * @param[in] reset : Raw reset vector including the Thumb bit.
 *
 * @return flash_partition_status_t : Structural validation result.
 * @retval FLASH_PARTITION_OK          Both vector words match the layout.
 * @retval FLASH_PARTITION_ERROR_SLOT  The core or slot is unknown.
 * @retval FLASH_PARTITION_ERROR_MSP   The initial stack top is incorrect.
 * @retval FLASH_PARTITION_ERROR_RESET The Thumb bit or entry range is invalid.
 *
 * @note This checks structure only. The writer checks the actual image length
 *       and CRC separately.
 */
flash_partition_status_t FlashPartition_CheckVectors(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot,
                                    uint32_t                                msp,
                                    uint32_t                              reset
                                                                              );

/**
 * @brief Read and validate the two boot words in a mapped application slot.
 *
 * @param[in] core : Target core, FLASH_CORE_CM7 or FLASH_CORE_CM4.
 * @param[in] slot : Application slot A or B on that core.
 *
 * @return flash_partition_status_t : Structural validation result.
 * @retval FLASH_PARTITION_OK          Both vector words match the layout.
 * @retval FLASH_PARTITION_ERROR_SLOT  The core or slot is unknown.
 * @retval FLASH_PARTITION_ERROR_MSP   The initial stack top is incorrect.
 * @retval FLASH_PARTITION_ERROR_RESET The Thumb bit or entry range is invalid.
 *
 * @note Keep the target bank idle throughout both reads. This function does
 *       not check the image CRC or select a boot target.
 */
flash_partition_status_t FlashPartition_CheckSlot(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot
                                                                              );

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __FLASH_PARTITION_H__ */
