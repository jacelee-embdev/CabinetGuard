/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file boot_jump.c
 *
 * @par dependencies
 * - boot_jump.h
 * - stdint.h
 * - stm32h7xx_hal.h
 * - boot_config.h
 * - flash_partition.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Transfer control from the CM7 bootloader to App A.
 *
 * Processing flow:
 *
 * Check the caller and the two vector words before stopping peripherals.
 * Quiesce the boot time bases, publish the SRAM4 tag and install App A's
 * vector table. Switch stacks and branch in one assembly block.
 *
 * @version v0.8.2 2026-12-25
 *
 * @note 1 tab == 4 spaces! Only CM7 App A is supported in this release.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "boot_jump.h"            /* Module header                            */

#include <stdint.h>               /* C standard library                       */

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "boot_config.h"          /* User modules                             */
#include "flash_partition.h"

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
 * @brief Validate the App A vector pair using the shared partition rules.
 *
 * @param[in] msp   : Initial stack pointer from vector word zero.
 * @param[in] reset : Raw reset vector including the Thumb bit.
 *
 * @return boot_status_t : Bootloader validation result.
 * @retval BOOT_OK          The vector pair is structurally valid.
 * @retval BOOT_ERROR_MSP   The initial MSP differs from the CM7 stack top.
 * @retval BOOT_ERROR_RESET The reset vector fails the App A layout check.
 *
 * @note The caller supplies the same two words used for the final branch.
 */
boot_status_t Bootloader_CheckVectors(uint32_t msp, uint32_t reset)
{
    /*********** 1. Validate against CM7 slot A ***********/
    const flash_partition_status_t status =
        FlashPartition_CheckVectors(FLASH_CORE_CM7, FLASH_SLOT_A, msp, reset);

    /*********** 2. Translate partition errors ************/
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
 * @brief Quiesce CM7 peripherals and interrupts before entering App A.
 *
 * @par Processing steps
 * 1. Stop SysTick and reset TIM2 and USART1 if their clocks are enabled.
 * 2. Disable external interrupts and clear pending requests.
 * 3. Disable any active caches and release the bootloader MPU settings.
 *
 * @return None.
 *
 * @note Enter with PRIMASK set. App A configures its own clocks, MPU and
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
        /* Discard cached instructions before entering App A. */
        SCB_DisableICache();
    }

    /* Let App A configure its own memory protection regions. */
    HAL_MPU_Disable();
}

/**
 * @brief Transfer execution to the validated CM7 App A reset handler.
 *
 * @par Processing steps
 * 1. Check privilege, stack selection and the App A vector pair.
 * 2. Mask interrupts and stop the peripherals used during boot.
 * 3. Publish the handoff tag and install the application vector table.
 * 4. Load MSP and branch to the saved Thumb entry in one assembly block.
 *
 * @return boot_status_t : Failure before handoff. A successful branch never
 *         returns.
 * @retval BOOT_ERROR_CONTEXT The caller is in Handler mode, unprivileged or on
 *                            PSP.
 * @retval BOOT_ERROR_MSP     The initial MSP differs from the CM7 stack top.
 * @retval BOOT_ERROR_RESET   The reset vector fails the App A layout check.
 *
 * @note App A must consume the SRAM4 tag and unmask interrupts. No C code may
 *       use the old stack once MSP changes.
 */
boot_status_t Bootloader_JumpToApp(void)
{
    /******* 1. Locate the vectors and handoff word *******/
    const volatile uint32_t * const p_vectors =
        (const volatile uint32_t *)BOOT_APP_A_BASE;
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

    status = Bootloader_CheckVectors(msp, reset);
    if (BOOT_OK != status)
    {
        return status;
    }

    /********* 4. Quiesce CM7 and reset its masks *********/
    /*
     * Set PRIMASK to block configurable exceptions during handoff.
     * App A must clear PRIMASK before relying on interrupts.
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
    /* Mark the bootloader handoff in SRAM4 for App A to detect and clear. */
    *p_flag   = BOOT_JUMP_MAGIC;

    /* Use App A vectors for exceptions. This does not change the PC. */
    SCB->VTOR = BOOT_APP_A_BASE;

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

/**************************** Function Definitions ****************************/
