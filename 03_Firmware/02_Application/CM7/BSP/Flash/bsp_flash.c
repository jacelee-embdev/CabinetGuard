/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_flash.c
 *
 * @par dependencies
 * - bsp_flash.h
 * - stddef.h
 * - stm32h7xx_hal.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Read, erase and program the STM32H757 internal Flash from CM7.
 *
 * Processing flow:
 *
 * Validate the entire range before unlocking a bank. Stage each word in
 * RAM, run one command from DTCM and relock before restoring interrupts.
 * The polling loop uses elapsed DWT cycles without resetting CYCCNT.
 *
 * @version v0.8.3 2026-12-25
 *
 * @note 1 tab == 4 spaces! CabinetGuard uses 480 MHz CM7 and 240 MHz AXI.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "bsp_flash.h"            /* Module header                            */

#include <stddef.h>               /* C standard library                       */

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define FLASH_ERASE_CYCLES   (480000000U * 4U)   /* Four seconds at 480 MHz.  */
#define FLASH_PROGRAM_CYCLES (480000000U / 10U)  /* 100 ms at 480 MHz.        */

/* A pending command, busy bank or partial programming buffer blocks access. */
#define FLASH_BUSY_MASK      (FLASH_SR_QW | FLASH_SR_BSY | FLASH_SR_WBNE)

/* Reject any command that would conflict with erase or programming. */
#define FLASH_COMMAND_MASK   (FLASH_CR_PG | FLASH_CR_SER | FLASH_CR_BER | \
                              FLASH_CR_FW | FLASH_CR_START)

/* Suppress branch target cache allocation and lookup during a command. */
#define FLASH_BTAC_MASK      (SCnSCB_ACTLR_DISBTACALLOC_Msk | \
                              SCnSCB_ACTLR_DISBTACREAD_Msk)

/* The linker loads this section from Flash and startup copies it to DTCM. */
#define FLASH_RAM_CODE       __attribute__((section(".RamFunc"), noinline))

_Static_assert(BSP_FLASH_SECTOR_BYTES == FLASH_SECTOR_SIZE, "Sector size");
_Static_assert(BSP_FLASH_WORD_BYTES ==
               FLASH_NB_32BITWORD_IN_FLASHWORD * sizeof(uint32_t), "Word size");

typedef struct flash_bank
{
    volatile uint32_t      *p_key;        /* Unlock key register.             */
    volatile uint32_t  *p_control;        /* Command and lock register.       */
    volatile uint32_t   *p_status;        /* Busy and error flags.            */
    volatile uint32_t    *p_clear;        /* Write-one-to-clear register.     */
} flash_bank_t;  /* Bank-local control and status registers */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

/* Linker limits include the entire CM7 region, even its unused space. */
extern const uint8_t __flash_region_start[];
extern const uint8_t __flash_region_end[];

static volatile uint8_t sg_in_use = 0U;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Check an entire byte range before accessing a Flash bank.
 *
 * @param[in] address  : First absolute byte address.
 * @param[in] length   : Number of bytes in the request.
 * @param[in] mutation : Zero for reads, nonzero for writes and erases.
 *
 * @return flash_status_t : Range and protection checks.
 * @retval BSP_FLASH_OK        The range is allowed for this operation.
 * @retval BSP_FLASH_ARGUMENT  The length is zero.
 * @retval BSP_FLASH_RANGE     The span lies outside a single Flash bank.
 * @retval BSP_FLASH_PROTECTED The span overlaps a protected region.
 *
 * @note Subtract the bank offset from its capacity before comparing lengths.
 *       This keeps unchecked input out of the end address.
 */
static FLASH_RAM_CODE flash_status_t Flash_CheckRange(
                                    const uint32_t                      address,
                                    const uint32_t                       length,
                                    const uint32_t                     mutation
                                                                               )
{
    /*********** 1. Check the length and start ************/
    if (0U == length)
    {
        return BSP_FLASH_ARGUMENT;
    }

    if ((address < FLASH_BANK1_BASE) || (address > FLASH_END))
    {
        return BSP_FLASH_RANGE;
    }

    /*********** 2. Bound the span to one bank ************/
    const uint32_t base = (address < FLASH_BANK2_BASE) ?
                          FLASH_BANK1_BASE : FLASH_BANK2_BASE;
    const uint32_t offset = address - base;
    if (length > ((FLASH_BANK2_BASE - FLASH_BANK1_BASE) - offset))
    {
        return BSP_FLASH_RANGE;
    }

    /******** 3. Protect fixed and linked regions *********/
    if (0U != mutation)
    {
        const uint32_t reserve = 4U * BSP_FLASH_SECTOR_BYTES;
        if ((offset < BSP_FLASH_SECTOR_BYTES) ||
            ((offset < (reserve + BSP_FLASH_SECTOR_BYTES)) &&
             ((offset + length) > reserve)) ||
            ((address < (uintptr_t)__flash_region_end) &&
             ((address + length) > (uintptr_t)__flash_region_start)))
        {
            return BSP_FLASH_PROTECTED;
        }
    }

    return BSP_FLASH_OK;
}

/**
 * @brief Claim the CM7 Flash driver without waiting for another user.
 *
 * @return flash_status_t : Driver ownership.
 * @retval BSP_FLASH_OK      This caller must eventually call Flash_End.
 * @retval BSP_FLASH_CONTEXT Invalid CPU mode or bank mapping.
 * @retval BSP_FLASH_BUSY    The driver or controller is busy.
 *
 * @note The local lock does not exclude CM4, DMA or another Flash driver. The
 *       caller coordinates those users.
 */
static FLASH_RAM_CODE flash_status_t Flash_Begin(void)
{
    /******* 1. Require privileged unswapped access *******/
    if ((0U != __get_IPSR()) || (0U != (__get_CONTROL() & CONTROL_nPRIV_Msk)) ||
        (0U != (FLASH->OPTSR_CUR & FLASH_OPTSR_SWAP_BANK_OPT)) ||
        (0U != (FLASH->OPTCR & FLASH_OPTCR_SWAP_BANK)))
    {
        return BSP_FLASH_CONTEXT;
    }

    /********* 2. Claim both banks under PRIMASK **********/
    const uint32_t primask = __get_PRIMASK();
    flash_status_t status  =  BSP_FLASH_BUSY;
    __disable_irq();
    if ((0U == sg_in_use) &&
        (0U == ((FLASH->SR1 | FLASH->SR2) &
                (FLASH_BUSY_MASK | FLASH_SR_CRC_BUSY))))
    {
        sg_in_use = 1U;
        __DMB();
        status = BSP_FLASH_OK;
    }

    /******* 3. Restore the previous interrupt mask *******/
    __set_PRIMASK(primask);

    return status;
}

/**
 * @brief Release the local driver after the last Flash access.
 *
 * @return None.
 *
 * @note Call only after a successful Flash_Begin. The memory barrier orders
 *       accesses before another CM7 user can claim the driver.
 */
static FLASH_RAM_CODE void Flash_End(void)
{
    /******* 1. Order accesses and release the lock *******/
    __DMB();
    sg_in_use = 0U;
}

/**
 * @brief Poll the selected bank for command completion.
 *
 * @param[in] p_bank : Valid register set for the active bank.
 * @param[in] limit  : Maximum elapsed DWT cycles for this command.
 *
 * @return flash_status_t : Controller completion status.
 * @retval BSP_FLASH_OK       The queue is idle and no error was detected.
 * @retval BSP_FLASH_TIMEOUT  The command exceeded its cycle budget.
 * @retval BSP_FLASH_HARDWARE An error flag is set or data remains buffered.
 *
 * @note The DWT counter must be running. A timeout returns before the status
 *       flags are acknowledged.
 */
static FLASH_RAM_CODE flash_status_t Flash_Wait(
                                    const flash_bank_t * const           p_bank,
                                    const uint32_t                        limit
                                                                               )
{
    /********** 1. Poll the queue and busy flags **********/
    /* Unsigned subtraction handles a CYCCNT wrap during the wait. */
    const uint32_t start = DWT->CYCCNT;
    while (0U != (*p_bank->p_status & (FLASH_SR_QW | FLASH_SR_BSY)))
    {
        if ((DWT->CYCCNT - start) >= limit)
        {
            return BSP_FLASH_TIMEOUT;
        }
    }

    /********* 2. Capture and acknowledge status **********/
    /* Both banks use the same bit positions in their raw status words. */
    const uint32_t flags = *p_bank->p_status;
    *p_bank->p_clear = flags & (FLASH_FLAG_ALL_ERRORS_BANK1 | FLASH_SR_EOP);

    /******* 3. Reject errors or a nonempty buffer ********/
    if (0U != (flags & (FLASH_FLAG_ALL_ERRORS_BANK1 | FLASH_SR_WBNE)))
    {
        return BSP_FLASH_HARDWARE;
    }

    return BSP_FLASH_OK;
}

/**
 * @brief Issue one sector erase or one 256-bit program operation.
 *
 * @par Processing steps
 * 1. Reject an active command and unlock the selected bank.
 * 2. Start the erase or write all eight words to the programming buffer.
 * 3. Wait for the controller, then restore and lock the bank.
 *
 * @param[in] p_bank  : Register pointers for the bank containing address.
 * @param[in] address : Sector start for erase or aligned Flash word for
 *                      programming.
 * @param[in] p_word  : Pointer to eight 32-bit words in RAM, or NULL for
 *                      erase.
 *
 * @return flash_status_t : Command and lock status.
 * @retval BSP_FLASH_OK       The operation completed and the bank is locked.
 * @retval BSP_FLASH_BUSY     A command bit was already set.
 * @retval BSP_FLASH_LOCK     Unlock or relock failed.
 * @retval BSP_FLASH_TIMEOUT  The command exceeded its cycle budget.
 * @retval BSP_FLASH_HARDWARE An error flag is set or data remains buffered.
 *
 * @note Run from DTCM with interrupts masked. A failed final lock check takes
 *       precedence over the wait result.
 */
static FLASH_RAM_CODE flash_status_t Flash_Command(
                                    const flash_bank_t * const           p_bank,
                                    const uint32_t                      address,
                                    const uint32_t * const               p_word
                                                                               )
{
    /*********** 1. Check the command register ************/
    volatile uint32_t * const p_control = p_bank->p_control;
    const uint32_t            saved     =        *p_control;
    if (0U != (saved & FLASH_COMMAND_MASK))
    {
        return BSP_FLASH_BUSY;
    }

    /********** 2. Unlock the bank if necessary ***********/
    if (0U != (saved & FLASH_CR_LOCK))
    {
        *p_bank->p_key = FLASH_KEY1;
        *p_bank->p_key = FLASH_KEY2;
        __DSB();
        if (0U != (*p_control & FLASH_CR_LOCK))
        {
            return BSP_FLASH_LOCK;
        }
    }

    /****** 3. Clear flags and select the operation *******/
    *p_bank->p_clear = FLASH_FLAG_ALL_ERRORS_BANK1 | FLASH_SR_EOP;
    const uint32_t config = saved & ~(FLASH_CR_LOCK | FLASH_CR_SNB |
                                      FLASH_CR_PSIZE);
    /* A NULL payload selects sector erase. */
    if (NULL == p_word)
    {
        /*** 3.1 Start sector erase ***/
        const uint32_t base = (address < FLASH_BANK2_BASE) ?
                              FLASH_BANK1_BASE : FLASH_BANK2_BASE;
        const uint32_t sector = (address - base) / BSP_FLASH_SECTOR_BYTES;

        *p_control = config | FLASH_CR_SER | FLASH_VOLTAGE_RANGE_3 |
                     (sector << FLASH_CR_SNB_Pos);
        *p_control |= FLASH_CR_START;
    }
    else
    {
        /**** 3.2 Program one word ****/
        *p_control = config | FLASH_VOLTAGE_RANGE_3 | FLASH_CR_PG;
        __DSB();
        __ISB();
        volatile uint32_t * const p_dst =
            (volatile uint32_t *)(uintptr_t)address;
        for (uint32_t i = 0U; i < FLASH_NB_32BITWORD_IN_FLASHWORD; ++i)
        {
            p_dst[i] = p_word[i];
        }
    }
    __DSB();
    __ISB();

    /*************** 4. Wait for completion ***************/
    const uint32_t limit = (NULL == p_word) ?
                           FLASH_ERASE_CYCLES : FLASH_PROGRAM_CYCLES;
    const flash_status_t status = Flash_Wait(p_bank, limit);

    /***** 5. Restore control bits and lock the bank ******/
    /* Always attempt to lock the bank, including after a timeout. */
    *p_control = saved & ~FLASH_CR_LOCK;
    *p_control |= FLASH_CR_LOCK;
    __DSB();
    if (0U == (*p_control & FLASH_CR_LOCK))
    {
        return BSP_FLASH_LOCK;
    }

    return status;
}

/**
 * @brief Run a single Flash command with interrupts masked on CM7.
 *
 * @par Processing steps
 * 1. Select the bank and check for competing commands while masked.
 * 2. Verify that the cycle counter can enforce the timeout.
 * 3. Limit instruction fetches, run the command and invalidate stale lines.
 * 4. Restore the prior cache, trace and interrupt enables.
 *
 * @param[in] address : Sector start for erase or aligned Flash word for
 *                      programming.
 * @param[in] p_word  : Pointer to eight 32-bit words in RAM, or NULL for
 *                      erase.
 *
 * @return flash_status_t : Execution status.
 * @retval BSP_FLASH_OK       The command completed.
 * @retval BSP_FLASH_BUSY     A bank or a command register is busy.
 * @retval BSP_FLASH_CONTEXT  The DWT counter did not advance.
 * @retval BSP_FLASH_LOCK     Unlock or relock failed.
 * @retval BSP_FLASH_TIMEOUT  The command exceeded its cycle budget.
 * @retval BSP_FLASH_HARDWARE An error flag is set or data remains buffered.
 *
 * @note The caller owns the driver and has already validated the range. Keep
 *       the running cycle count intact for other users of DWT.
 */
static FLASH_RAM_CODE flash_status_t Flash_Execute(
                                    const uint32_t                      address,
                                    const uint32_t * const               p_word
                                                                               )
{
    /******* 1. Select the physical bank registers ********/
    flash_bank_t bank;
    if (address < FLASH_BANK2_BASE)
    {
        bank.p_key     = &FLASH->KEYR1;
        bank.p_control =   &FLASH->CR1;
        bank.p_status  =   &FLASH->SR1;
        bank.p_clear   =  &FLASH->CCR1;
    }
    else
    {
        bank.p_key     = &FLASH->KEYR2;
        bank.p_control =   &FLASH->CR2;
        bank.p_status  =   &FLASH->SR2;
        bank.p_clear   =  &FLASH->CCR2;
    }

    /****** 2. Mask interrupts and check both banks *******/
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (0U != ((FLASH->SR1 | FLASH->SR2) &
               (FLASH_BUSY_MASK | FLASH_SR_CRC_BUSY)))
    {
        __set_PRIMASK(primask);
        return BSP_FLASH_BUSY;
    }

    /******** 3. Enable tracing and sample CYCCNT *********/
    const uint32_t trace = CoreDebug->DEMCR & CoreDebug_DEMCR_TRCENA_Msk;
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    __DSB();
    __ISB();
    const uint32_t counter = DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk;
    /* Other timing clients may already use CYCCNT. Do not reset it. */
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    const uint32_t sample = DWT->CYCCNT;
    __DSB();
    __ISB();

    /****** 4. Guard the command and refresh caches *******/
    flash_status_t status = BSP_FLASH_CONTEXT;
    if (sample != DWT->CYCCNT)
    {
        /***** 4.1 Limit fetches ******/
        const uint32_t actlr  =             SCnSCB->ACTLR;
        const uint32_t icache = SCB->CCR & SCB_CCR_IC_Msk;
        SCnSCB->ACTLR = actlr | FLASH_BTAC_MASK;
        __DSB();
        SCB->CCR     &= ~SCB_CCR_IC_Msk;
        SCB->ICIALLU  =              0U;
        __DSB();
        __ISB();

        /**** 4.2 Set write timing ****/
        /* RM0399, Table 16: VOS0, AXI 240 MHz, WRHIGHFREQ = 10. */
        if (FLASH_ACR_WRHIGHFREQ_1 != (FLASH->ACR & FLASH_ACR_WRHIGHFREQ))
        {
            __HAL_FLASH_SET_PROGRAM_DELAY(FLASH_ACR_WRHIGHFREQ_1);
            __DSB();
        }
        status = Flash_Command(&bank, address, p_word);

        /***** 4.3 Refresh caches *****/
        if (0U != (SCB->CCR & SCB_CCR_DC_Msk))
        {
            const int32_t bytes = (NULL == p_word) ?
                                  BSP_FLASH_SECTOR_BYTES : BSP_FLASH_WORD_BYTES;
            SCB_InvalidateDCache_by_Addr((void *)(uintptr_t)address, bytes);
        }
        SCB->ICIALLU = 0U;
        __DSB();
        SCB->CCR      |= icache;
        SCnSCB->ACTLR  =  actlr;
        __DSB();
        __ISB();
    }

    /******* 5. Restore tracing and interrupt state *******/
    if (0U == counter)
    {
        DWT->CTRL &= ~DWT_CTRL_CYCCNTENA_Msk;
    }
    if (0U == trace)
    {
        CoreDebug->DEMCR &= ~CoreDebug_DEMCR_TRCENA_Msk;
    }
    __set_PRIMASK(primask);

    return status;
}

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
FLASH_RAM_CODE flash_status_t Flash_EraseSectors(
                                    const uint32_t                         bank,
                                    const uint32_t                 first_sector,
                                    const uint32_t                  last_sector
                                                                               )
{
    /*********** 1. Check bank and sector order ***********/
    if (((BSP_FLASH_BANK_1 != bank) && (BSP_FLASH_BANK_2 != bank)) ||
        (first_sector > last_sector))
    {
        return BSP_FLASH_ARGUMENT;
    }
    if (last_sector >= FLASH_SECTOR_TOTAL)
    {
        return BSP_FLASH_RANGE;
    }

    /********** 2. Validate the whole erase span **********/
    const uint32_t base = (BSP_FLASH_BANK_1 == bank) ?
                          FLASH_BANK1_BASE : FLASH_BANK2_BASE;
    const uint32_t address = base + (first_sector * BSP_FLASH_SECTOR_BYTES);
    const uint32_t length = (last_sector - first_sector + 1U) *
                            BSP_FLASH_SECTOR_BYTES;
    flash_status_t status = Flash_CheckRange(address, length, 1U);
    if (BSP_FLASH_OK != status)
    {
        return status;
    }

    /**************** 3. Claim the driver *****************/
    status = Flash_Begin();
    if (BSP_FLASH_OK != status)
    {
        return status;
    }

    /********** 4. Erase and verify each sector ***********/
    for (uint32_t i = first_sector; i <= last_sector; ++i)
    {
        /****** 4.1 Erase sector ******/
        const uint32_t target = base + (i * BSP_FLASH_SECTOR_BYTES);
        status = Flash_Execute(target, NULL);
        if (BSP_FLASH_OK != status)
        {
            break;
        }

        /***** 4.2 Verify erasure *****/
        /* Every 32-bit lane must read back as erased. */
        const volatile uint32_t * const p_sector =
            (const volatile uint32_t *)(uintptr_t)target;
        const uint32_t words = BSP_FLASH_SECTOR_BYTES / sizeof(uint32_t);
        for (uint32_t j = 0U; j < words; ++j)
        {
            if (UINT32_MAX != p_sector[j])
            {
                status = BSP_FLASH_VERIFY;
                break;
            }
        }
        if (BSP_FLASH_OK != status)
        {
            break;
        }
    }

    /*************** 5. Release the driver ****************/
    Flash_End();

    return status;
}

/**
 * @brief Stage a single Flash word and check its entire readback.
 *
 * @param[in] address : Validated 32-byte aligned destination.
 * @param[in] p_data  : Stable source containing at least length bytes.
 * @param[in] length  : Payload length from 1 to BSP_FLASH_WORD_BYTES.
 *
 * @return flash_status_t : Single-word programming result.
 * @retval BSP_FLASH_OK         The destination matches the padded word.
 * @retval BSP_FLASH_NOT_ERASED At least one destination bit is clear.
 * @retval BSP_FLASH_VERIFY     Readback differs from the staged word.
 * @retval BSP_FLASH_BUSY       A bank is busy.
 * @retval BSP_FLASH_CONTEXT    The cycle counter is unavailable.
 * @retval BSP_FLASH_LOCK       Unlock or relock failed.
 * @retval BSP_FLASH_TIMEOUT    The command exceeded its cycle budget.
 * @retval BSP_FLASH_HARDWARE   An error flag is set or data remains buffered.
 *
 * @note The caller owns the driver. Skipping all-ones data preserves the
 *       hidden ECC bits of an erased word.
 */
static FLASH_RAM_CODE flash_status_t Flash_WriteWord(
                                    const uint32_t                      address,
                                    const uint8_t * const                p_data,
                                    const uint32_t                       length
                                                                               )
{
    /****** 1. Prepare a RAM copy and check erasure *******/
    uint32_t word[FLASH_NB_32BITWORD_IN_FLASHWORD];
    /* Keep the staging loop local even when GCC recognizes memcpy. */
    volatile uint8_t * const p_bytes = (volatile uint8_t *)word;
    const volatile uint32_t * const p_dst =
        (const volatile uint32_t *)(uintptr_t)address;
    for (uint32_t i = 0U; i < FLASH_NB_32BITWORD_IN_FLASHWORD; ++i)
    {
        if (UINT32_MAX != p_dst[i])
        {
            return BSP_FLASH_NOT_ERASED;
        }
        word[i] = UINT32_MAX;
    }

    /****** 2. Copy the payload over erased padding *******/
    for (uint32_t i = 0U; i < length; ++i)
    {
        p_bytes[i] = p_data[i];
    }

    /*********** 3. Skip an all-ones Flash word ***********/
    /* Leave an all-ones word erased, including its hidden ECC bits. */
    uint32_t bits = UINT32_MAX;
    for (uint32_t i = 0U; i < FLASH_NB_32BITWORD_IN_FLASHWORD; ++i)
    {
        bits &= word[i];
    }
    if (UINT32_MAX == bits)
    {
        return BSP_FLASH_OK;
    }

    /********** 4. Program from the staged word ***********/
    const flash_status_t status = Flash_Execute(address, word);
    if (BSP_FLASH_OK != status)
    {
        return status;
    }

    /******** 5. Compare all eight readback words *********/
    for (uint32_t i = 0U; i < FLASH_NB_32BITWORD_IN_FLASHWORD; ++i)
    {
        if (word[i] != p_dst[i])
        {
            return BSP_FLASH_VERIFY;
        }
    }

    return BSP_FLASH_OK;
}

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
FLASH_RAM_CODE flash_status_t Flash_Write(
                                    const uint32_t                      address,
                                    const uint8_t * const                p_data,
                                    const uint32_t                       length
                                                                               )
{
    /********* 1. Check the source and alignment **********/
    if (NULL == p_data)
    {
        return BSP_FLASH_ARGUMENT;
    }
    if (0U != (address % BSP_FLASH_WORD_BYTES))
    {
        return BSP_FLASH_ALIGNMENT;
    }

    /********* 2. Validate the destination range **********/
    flash_status_t status = Flash_CheckRange(address, length, 1U);
    if (BSP_FLASH_OK != status)
    {
        return status;
    }

    /******* 3. Exclude overlap with padded output ********/
    /* Account for the final padded word when checking source overlap. */
    const uintptr_t source = (uintptr_t)p_data;
    const uint32_t padded = (length + BSP_FLASH_WORD_BYTES - 1U) &
                            ~(BSP_FLASH_WORD_BYTES - 1U);
    if (((source < address) && ((address - source) < length)) ||
        ((source >= address) && ((source - address) < padded)))
    {
        return BSP_FLASH_ARGUMENT;
    }

    /**************** 4. Claim the driver *****************/
    status = Flash_Begin();
    if (BSP_FLASH_OK != status)
    {
        return status;
    }

    /********* 5. Program consecutive Flash words *********/
    for (uint32_t offset = 0U; offset < length; offset += BSP_FLASH_WORD_BYTES)
    {
        const uint32_t left = length - offset;
        const uint32_t chunk = (left < BSP_FLASH_WORD_BYTES) ?
                               left : BSP_FLASH_WORD_BYTES;
        status = Flash_WriteWord(address + offset, &p_data[offset], chunk);
        if (BSP_FLASH_OK != status)
        {
            break;
        }
    }

    /*************** 6. Release the driver ****************/
    Flash_End();

    return status;
}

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
FLASH_RAM_CODE flash_status_t Flash_Read(
                                    const uint32_t                      address,
                                    uint8_t * const                      p_data,
                                    const uint32_t                       length
                                                                               )
{
    /************* 1. Check the output buffer *************/
    if (NULL == p_data)
    {
        return BSP_FLASH_ARGUMENT;
    }

    const uintptr_t destination = (uintptr_t)p_data;
    if ((destination >= FLASH_BANK1_BASE) && (destination <= FLASH_END))
    {
        return BSP_FLASH_ARGUMENT;
    }

    /************ 2. Validate the source span *************/
    flash_status_t status = Flash_CheckRange(address, length, 0U);
    if (BSP_FLASH_OK != status)
    {
        return status;
    }

    /**************** 3. Claim the driver *****************/
    status = Flash_Begin();
    if (BSP_FLASH_OK != status)
    {
        return status;
    }

    /********** 4. Copy bytes from mapped Flash ***********/
    const volatile uint8_t * const p_src =
        (const volatile uint8_t *)(uintptr_t)address;
    for (uint32_t i = 0U; i < length; ++i)
    {
        p_data[i] = p_src[i];
    }

    /*************** 5. Release the driver ****************/
    Flash_End();

    return BSP_FLASH_OK;
}

/**************************** Function Definitions ****************************/
