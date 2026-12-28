/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_flash.h
 *
 * @par dependencies
 * - stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Synchronous CM7 access to the two STM32H757 internal Flash banks.
 *
 * Processing flow:
 *
 * Select an inactive region, erase its sectors, program each Flash word
 * once and read back the image. Calls stop on the first error. Previously
 * completed words or sectors are not rolled back.
 *
 * @version v0.8.3 2026-12-25
 *
 * @note 1 tab == 4 spaces! Use privileged CM7 thread mode. The caller owns
 *       slot selection, CM4 quiescence, DMA exclusion and watchdog timing.
 *       Keep other Flash users and Flash interrupts off during mutations.
 *       Interrupts are masked per sector or word. No bank swapping.
 *
 ******************************************************************************/

#ifndef __BSP_FLASH_H__
#define __BSP_FLASH_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define BSP_FLASH_BANK_1       (1U)            /* CM7 image bank.             */
#define BSP_FLASH_BANK_2       (2U)            /* CM4 image bank.             */
#define BSP_FLASH_WORD_BYTES   (32U)           /* Programming unit in bytes.  */
#define BSP_FLASH_SECTOR_BYTES (128U * 1024U)  /* Erase unit in bytes.        */

typedef enum flash_status
{
    BSP_FLASH_OK         =   0,  /* Request completed.                        */
    BSP_FLASH_ARGUMENT   =  -1,  /* Invalid bank, pointer, length or order.   */
    BSP_FLASH_RANGE      =  -2,  /* Outside Flash or across a bank boundary.  */
    BSP_FLASH_ALIGNMENT  =  -3,  /* Destination is not Flash-word aligned.    */
    BSP_FLASH_PROTECTED  =  -4,  /* Boot, reserve or linked CM7 region.       */
    BSP_FLASH_BUSY       =  -5,  /* Driver or hardware already in use.        */
    BSP_FLASH_CONTEXT    =  -6,  /* Invalid CPU mode, counter or bank map.    */
    BSP_FLASH_LOCK       =  -7,  /* Lock or unlock failed.                    */
    BSP_FLASH_TIMEOUT    =  -8,  /* Completion deadline exceeded.             */
    BSP_FLASH_HARDWARE   =  -9,  /* Flash controller reported an error.       */
    BSP_FLASH_NOT_ERASED = -10,  /* Destination word is not erased.           */
    BSP_FLASH_VERIFY     = -11,  /* Erase or write readback mismatch.         */
} flash_status_t;  /* Flash operation result */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Erase and verify an inclusive range of sectors in one bank.
 *
 * @par Processing steps
 * 1. Validate the complete range before issuing the first command.
 * 2. Erase one sector at a time and check every 32-bit word.
 * 3. Stop at the first error and release the driver.
 *
 * @param[in] bank         : BSP_FLASH_BANK_1 or BSP_FLASH_BANK_2.
 * @param[in] first_sector : First bank-local sector index, from 0 to 7.
 * @param[in] last_sector  : Last index in the same bank, at least
 *                           first_sector.
 *
 * @return flash_status_t : Erase result or first failure.
 * @retval BSP_FLASH_OK        Every word in the selected sectors reads as
 *                             erased.
 * @retval BSP_FLASH_ARGUMENT  Unknown bank or reversed sector range.
 * @retval BSP_FLASH_RANGE     A sector falls outside the bank.
 * @retval BSP_FLASH_PROTECTED The span overlaps a protected region.
 * @retval BSP_FLASH_BUSY      The driver or controller is busy.
 * @retval BSP_FLASH_CONTEXT   Invalid context, bank mapping or counter.
 * @retval BSP_FLASH_LOCK      Unlock or relock failed.
 * @retval BSP_FLASH_TIMEOUT   The command exceeded its cycle budget.
 * @retval BSP_FLASH_HARDWARE  An error flag is set or data remains buffered.
 * @retval BSP_FLASH_VERIFY    A word did not read back as erased.
 *
 * @note Sectors 0 and 4 of both banks and the linked CM7 image are protected.
 *       Earlier sectors remain erased if a later command fails.
 */
flash_status_t Flash_EraseSectors(
                                    uint32_t                               bank,
                                    uint32_t                       first_sector,
                                    uint32_t                        last_sector
                                                                              );

/**
 * @brief Program a contiguous buffer and verify each Flash word.
 *
 * @par Processing steps
 * 1. Reject invalid, protected and overlapping ranges before programming.
 * 2. Stage up to 32 bytes at a time and verify the full destination word.
 * 3. Release the driver on success or after the first failed word.
 *
 * @param[in] address : Absolute destination aligned to BSP_FLASH_WORD_BYTES.
 * @param[in] p_data  : Stable input buffer outside the padded destination
 *                      range.
 * @param[in] length  : Number of payload bytes, greater than zero.
 *
 * @return flash_status_t : Programming result or first failure.
 * @retval BSP_FLASH_OK         All requested bytes and padding were verified.
 * @retval BSP_FLASH_ARGUMENT   Missing data, zero length or overlapping
 *                              buffers.
 * @retval BSP_FLASH_ALIGNMENT  The destination is not word aligned.
 * @retval BSP_FLASH_RANGE      The span lies outside a single Flash bank.
 * @retval BSP_FLASH_PROTECTED  The span overlaps a protected region.
 * @retval BSP_FLASH_BUSY       The driver or controller is busy.
 * @retval BSP_FLASH_CONTEXT    Invalid context, bank mapping or counter.
 * @retval BSP_FLASH_LOCK       Unlock or relock failed.
 * @retval BSP_FLASH_TIMEOUT    The command exceeded its cycle budget.
 * @retval BSP_FLASH_HARDWARE   An error flag is set or data remains buffered.
 * @retval BSP_FLASH_NOT_ERASED A destination word contains programmed bits.
 * @retval BSP_FLASH_VERIFY     Readback differs from the staged word.
 *
 * @note Only the last fragment may end in a partial word. Its unused bytes are
 *       padded with 0xFF. A failed call can leave earlier words programmed.
 */
flash_status_t Flash_Write(
                                    uint32_t                            address,
                                    const uint8_t * const                p_data,
                                    uint32_t                             length
                                                                              );

/**
 * @brief Copy bytes from a single Flash bank into caller-owned RAM.
 *
 * @param[in]  address : Absolute source address with no alignment requirement.
 * @param[out] p_data  : Writable RAM buffer with space for length bytes.
 * @param[in]  length  : Number of bytes to copy, greater than zero.
 *
 * @return flash_status_t : Copy result.
 * @retval BSP_FLASH_OK       The requested bytes were copied.
 * @retval BSP_FLASH_ARGUMENT Missing buffer, Flash destination or zero length.
 * @retval BSP_FLASH_RANGE    The span lies outside a single Flash bank.
 * @retval BSP_FLASH_BUSY     The driver or controller is busy.
 * @retval BSP_FLASH_CONTEXT  Invalid CPU mode or bank mapping.
 *
 * @note The caller guarantees the full output buffer is writable. Reading does
 *       not change the Flash lock state.
 */
flash_status_t Flash_Read(
                                    uint32_t                            address,
                                    uint8_t * const                      p_data,
                                    uint32_t                             length
                                                                              );

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BSP_FLASH_H__ */
