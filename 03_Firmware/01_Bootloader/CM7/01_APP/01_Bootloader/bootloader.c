/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bootloader.c
 *
 * @par dependencies
 * - bootloader.h
 * - stddef.h, stdint.h
 * - stm32h7xx_hal.h
 * - debug_config.h, elog.h
 * - boot_config.h, eeprom_partition_mgr.h, flash_partition_mgr.h
 * - main.h, iwdg.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Select and start the CM7 application from the EEPROM boot record.
 *
 * Processing flow:
 *
 * Load the boot record and let BootRecord account for a pending trial.
 * Check the caller and the two vector words before stopping peripherals.
 * Quiesce the boot time bases, publish the SRAM4 tag and install the app
 * vector table. Switch stacks and branch in one assembly block.
 *
 * @version v0.8.5 2026-12-28
 *
 * @note 1 tab == 4 spaces! Both CM7 application slots are supported.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "bootloader.h"           /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "debug_config.h"         /* Middleware                               */
#if DEBUG_LOG_ENABLE
#define LOG_TAG "CM7"
#include "elog.h"
#endif  /* DEBUG_LOG_ENABLE */

#include "boot_config.h"          /* User modules                             */
#include "eeprom_partition_mgr.h"
#include "flash_partition_mgr.h"
#include "main.h"
#include "iwdg.h"

/********************************** Includes **********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Check that the current CM7 context permits a direct handoff.
 *
 * @return boot_status_t : Execution context.
 * @retval BOOT_OK            The caller runs in privileged Thread mode on MSP.
 * @retval BOOT_ERROR_CONTEXT The caller is in Handler mode, unprivileged or on
 *                            PSP.
 */
static boot_status_t Bootloader_CheckContext(void)
{
    /*************** 1. Require Thread mode ***************/
    if (0U != __get_IPSR())
    {
        return BOOT_ERROR_CONTEXT;
    }

    /*********** 2. Check privileged execution ************/
    const uint32_t control = __get_CONTROL();
    if (0U != (control & CONTROL_nPRIV_Msk))
    {
        return BOOT_ERROR_CONTEXT;
    }

    /************* 3. Require the main stack **************/
    if (0U != (control & CONTROL_SPSEL_Msk))
    {
        return BOOT_ERROR_CONTEXT;
    }

    return BOOT_OK;
}

/**
 * @brief Validate the selected vector pair using the shared partition rules.
 *
 * @param[in] slot  : Target CM7 application slot (A or B).
 * @param[in] msp   : Initial stack pointer from vector word zero.
 * @param[in] reset : Raw reset vector including the Thumb bit.
 *
 * @return boot_status_t : Bootloader validation result.
 * @retval BOOT_OK          The vector pair is structurally valid.
 * @retval BOOT_ERROR_SLOT  Invalid application slot.
 * @retval BOOT_ERROR_MSP   The initial MSP differs from the CM7 stack top.
 * @retval BOOT_ERROR_RESET The reset vector fails the selected slot layout check.
 *
 * @note The caller supplies the same two words used for the final branch.
 */
boot_status_t Bootloader_CheckVectors(flash_slot_t slot,
                                      uint32_t msp,
                                      uint32_t reset)
{
    /*********** 1. Validate the selected slot ***********/
    const flash_partition_status_t status =
        FlashPartition_CheckVectors(FLASH_CORE_CM7, slot, msp, reset);

    /*********** 2. Translate partition errors ************/
    if (FLASH_PARTITION_ERROR_SLOT == status)
    {
        return BOOT_ERROR_SLOT;
    }
    if (FLASH_PARTITION_ERROR_MSP == status)
    {
        return BOOT_ERROR_MSP;
    }
    if (FLASH_PARTITION_OK != status)
    {
        return BOOT_ERROR_RESET;
    }

    return BOOT_OK;
}

/**
 * @brief Quiesce CM7 peripherals and interrupts before entering the app.
 *
 * @par Processing steps
 * 1. Stop SysTick and reset clocked TIM2, USART1 and I2C4 peripherals.
 * 2. Disable external interrupts and clear pending requests.
 * 3. Disable any active caches and release the bootloader MPU settings.
 *
 * @return None.
 *
 * @note Enter with PRIMASK set. The app configures its own clocks, MPU and
 *       caches.
 */
static void Bootloader_PrepareJump(void)
{
    /************** 1. Stop boot peripherals **************/
    /* ICTR reports the number of 32-IRQ groups minus one. */
    const uint32_t banks = (SCnSCB->ICTR & SCnSCB_ICTR_INTLINESNUM_Msk) + 1U;

    /* Stop SysTick and its interrupt, then clear the reload and count. */
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;

    /* Reset the SystemView time base if the bootloader used TIM2. */
    if (__HAL_RCC_TIM2_IS_CLK_ENABLED())
    {
        __HAL_RCC_TIM2_FORCE_RESET();
        __HAL_RCC_TIM2_RELEASE_RESET();
    }

    /* Reset the debug UART after the last boot message has been sent. */
    if (__HAL_RCC_USART1_IS_CLK_ENABLED())
    {
        __HAL_RCC_USART1_FORCE_RESET();
        __HAL_RCC_USART1_RELEASE_RESET();
    }

    /* Reset I2C4 after the last EEPROM transfer has completed. */
    if (__HAL_RCC_I2C4_IS_CLK_ENABLED())
    {
        __HAL_RCC_I2C4_FORCE_RESET();
        __HAL_RCC_I2C4_RELEASE_RESET();
    }

    /**** 2. Clear interrupt enables and pending bits *****/
    /*
     * Writing ones disables each external IRQ (ICER) and clears its
     * pending state (ICPR).
     */
    for (uint32_t index = 0U; index < banks; index++)
    {
        NVIC->ICER[index] = UINT32_MAX;
        NVIC->ICPR[index] = UINT32_MAX;
    }

    /* SysTick and PendSV are core exceptions, cleared separately. */
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;

    /* Wait for the interrupt register writes to complete. */
    __DSB();
    /* Fetch the next instructions with the updated interrupt state. */
    __ISB();

    /*********** 3. Disable caches and the MPU ************/
    if (0U != (SCB->CCR & SCB_CCR_DC_Msk))
    {
        /* Write back dirty data and invalidate the cache lines. */
        SCB_DisableDCache();
    }
    if (0U != (SCB->CCR & SCB_CCR_IC_Msk))
    {
        /* Discard cached instructions before entering the app. */
        SCB_DisableICache();
    }

    /* Let the app configure its own memory protection regions. */
    HAL_MPU_Disable();
}

/**
 * @brief Transfer execution to the selected CM7 reset handler.
 *
 * @par Processing steps
 * 1. Check privilege, stack selection and the selected vector pair.
 * 2. Refresh IWDG1, mask interrupts and stop the boot peripherals.
 * 3. Publish the handoff tag and install the application vector table.
 * 4. Load MSP and branch to the saved Thumb entry in one assembly block.
 *
 * @param[in] slot : Target CM7 application slot (A or B).
 *
 * @return boot_status_t : Failure before handoff. A successful branch never
 *         returns.
 * @retval BOOT_ERROR_CONTEXT The caller is in Handler mode, unprivileged or on
 *                            PSP.
 * @retval BOOT_ERROR_SLOT    Invalid application slot.
 * @retval BOOT_ERROR_MSP     The initial MSP differs from the CM7 stack top.
 * @retval BOOT_ERROR_RESET   The reset vector fails the selected slot layout check.
 *
 * @note The app must consume the SRAM4 tag and unmask interrupts. No C code may
 *       use the old stack once MSP changes.
 */
boot_status_t Bootloader_JumpToApp(flash_slot_t slot)
{
    /******* 1. Locate the vectors and handoff word *******/
    const flash_partition_t * const p_info =
        FlashPartition_GetInfo(FLASH_CORE_CM7, slot);

    if (NULL == p_info)
    {
        return BOOT_ERROR_SLOT;
    }

    const volatile uint32_t * const p_vectors =
        (const volatile uint32_t *)(uintptr_t)p_info->base;
    volatile uint32_t * const p_flag = (volatile uint32_t *)BOOT_JUMP_FLAG_ADDR;

    /*********** 2. Check the execution context ***********/
    boot_status_t status = Bootloader_CheckContext();
    if (BOOT_OK != status)
    {
        return status;
    }

    /******** 3. Validate a single vector snapshot ********/
    const uint32_t msp   = p_vectors[0U];
    const uint32_t reset = p_vectors[1U];

    status = Bootloader_CheckVectors(slot, msp, reset);
    if (BOOT_OK != status)
    {
        return status;
    }

#if DEBUG_LOG_ENABLE
    log_i("Bootloader: Jumping to APP %s at 0x%08lX...",
          (FLASH_SLOT_A == slot) ? "A" : "B", (unsigned long)p_info->base);
#endif  /* DEBUG_LOG_ENABLE */

    /********* 4. Quiesce CM7 and reset its masks *********/
    /* Give the selected app a fresh watchdog interval for startup. */
    __HAL_IWDG_RELOAD_COUNTER(&hiwdg1);

    /*
     * Set PRIMASK to block configurable exceptions during handoff.
     * The app must clear PRIMASK before relying on interrupts.
     */
    __disable_irq();

    /* Stop boot peripherals, clear pending IRQs and disable caches and MPU. */
    Bootloader_PrepareJump();

    /* Remove the priority threshold. PRIMASK still blocks normal IRQs. */
    __set_BASEPRI(0U);

    /* Clear the fault mask so HardFault can run. PRIMASK stays set. */
    __set_FAULTMASK(0U);

    /* Select privileged Thread mode on MSP and clear the FP context flag. */
    __set_CONTROL(0U);
    /* Apply the new CONTROL settings before continuing. */
    __ISB();

    /******** 5. Publish the tag and install VTOR *********/
    /* Mark the bootloader handoff in SRAM4 for the app to detect and clear. */
    *p_flag   = BOOT_JUMP_MAGIC;

    /* Use the selected vector table for exceptions. */
    SCB->VTOR = p_info->base;

    /* Complete the SRAM4 and VTOR writes before the branch. */
    __DSB();
    /* Synchronize instruction execution with the new vector table. */
    __ISB();

    /************ 6. Switch stacks and branch *************/
    /*
     * %0 holds the initial MSP. %1 holds Reset_Handler with bit 0 set.
     * MSR loads the new stack top. BX branches to the Thumb entry.
     * Keep both instructions together so C cannot use the old stack frame.
     * The "r" constraints put both inputs in registers. The "memory"
     * clobber prevents GCC from moving memory accesses across this block.
     */
    __asm volatile (
        "msr msp, %0\n"
        "bx %1\n"
        :
        : "r" (msp), "r" (reset)
        : "memory"
    );

    /* Tell GCC that the branch above never returns to this function. */
    __builtin_unreachable();
}

/**
 * @brief Select and start the CM7 application from the EEPROM boot record.
 *
 * @return None. Control passes to the application or to Error_Handler.
 *
 * @note PrepareBoot persists a trial before the jump. Calling it twice
 *       would charge the same boot attempt twice.
 */
void Bootloader_Run(void)
{
    /************** 1. Check CM4 boot policy **************/
#if DEBUG_LOG_ENABLE
    if ((0U != (FLASH->OPTSR_CUR & FLASH_OPTSR_BCM4)) ||
        (0U != (RCC->GCR & RCC_GCR_BOOT_C2)))
    {
        log_w("CM4 boot is already enabled.");
    }
#endif  /* DEBUG_LOG_ENABLE */

    /*********** 2. Load the latest boot record ***********/
    eeprom_boot_record_t record = {0};
    const eeprom_boot_record_status_t load_status =
        EEPROMBootRecord_Load(&record);

    /* An empty record uses defaults. A bus error must not start a trial. */
    if ((EEPROM_BOOT_RECORD_OK != load_status) &&
        (EEPROM_BOOT_RECORD_DEFAULTS != load_status))
    {
#if DEBUG_LOG_ENABLE
        log_e("Boot record load failed, status=%d.", (int)load_status);
#endif  /* DEBUG_LOG_ENABLE */
        Error_Handler();
        return;
    }

    /*********** 3. Select the CM7 boot target ************/
    /* PrepareBoot accounts for a trial once, before the jump. */
    const flash_slot_t slot = EEPROMBootRecord_PrepareBoot(&record);

#if DEBUG_LOG_ENABLE
    if (EEPROM_BOOT_RECORD_DEFAULTS == load_status)
    {
        log_w("No valid boot record. Using defaults.");
    }

    const char * const active_name =
        (FLASH_SLOT_A == record.active_slot) ? "APP A" : "APP B";
    const char * const pending_name =
        (0U == (record.flags & EEPROM_BOOT_RECORD_FLAG_PENDING)) ? "NONE" :
        (FLASH_SLOT_A == record.pending_slot) ? "APP A" : "APP B";

    log_i("Active slot  : %s", active_name);
    log_i("Pending slot : %s", pending_name);
    log_i("Boot trial   : %u", (unsigned int)record.boot_trial);
#endif  /* DEBUG_LOG_ENABLE */

    /********** 4. Hand off or await IWDG1 reset **********/
    if ((FLASH_SLOT_A != slot) && (FLASH_SLOT_B != slot))
    {
#if DEBUG_LOG_ENABLE
        log_e("No valid CM7 boot target. Waiting for IWDG1 reset.");
#endif  /* DEBUG_LOG_ENABLE */
        Error_Handler();
        return;
    }

    const boot_status_t boot_status = Bootloader_JumpToApp(slot);
    if (BOOT_OK != boot_status)
    {
#if DEBUG_LOG_ENABLE
        log_e("APP %s jump failed, status=%d.",
              (FLASH_SLOT_A == slot) ? "A" : "B", (int)boot_status);
#endif  /* DEBUG_LOG_ENABLE */
        Error_Handler();
    }
}

/**************************** Function Definitions ****************************/
