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

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define BOOT_THUMB_BIT       (1U)     /* Bit zero selects Thumb state.        */
#define BOOT_CORE_VECTORS    (16U)    /* Initial MSP and core exceptions.     */

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Require privileged Thread mode using the main stack.
 * @retval BOOT_OK            The caller can hand control to App A.
 * @retval BOOT_ERROR_CONTEXT The caller fails a mode or stack check.
 */
static boot_status_t Bootloader_CheckContext(void)
{
    /**************** 1. Check Thread mode ****************/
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

    /*************** 3. Check MSP selection ***************/
    if (0U != (control & CONTROL_SPSEL_Msk))
    {
        return BOOT_ERROR_CONTEXT;
    }

    return BOOT_OK;
}

/**
 * @brief Check the stack top and the Thumb entry against the App A layout.
 * @param[in] msp   : Initial MSP from the first vector word.
 * @param[in] reset : Reset vector with the Thumb bit intact.
 * @return boot_status_t : BOOT_OK or the first vector error.
 */
boot_status_t Bootloader_CheckVectors(uint32_t msp, uint32_t reset)
{
    /************** 1. Check the initial MSP **************/
    if (BOOT_APP_A_MSP != msp)
    {
        return BOOT_ERROR_MSP;
    }

    /*************** 2. Check the Thumb bit ***************/
    if (0U == (reset & BOOT_THUMB_BIT))
    {
        return BOOT_ERROR_RESET;
    }

    /********** 3. Check the reset entry address **********/
    /* WAKEUP_PIN is the last IRQ in the STM32H757 CM7 startup table. */
    const uint32_t count = BOOT_CORE_VECTORS + WAKEUP_PIN_IRQn + 1U;

    const uint32_t code_start = BOOT_APP_A_BASE + count * sizeof(uint32_t);
    const uint32_t slot_limit =     BOOT_APP_A_BASE + BOOT_APP_A_SIZE_BYTES;
    const uint32_t entry      =                     reset & ~BOOT_THUMB_BIT;

    if ((entry < code_start) || (entry >= slot_limit))
    {
        return BOOT_ERROR_RESET;
    }

    return BOOT_OK;
}

/**
 * @brief Stop boot peripherals and clear enabled and pending CM7 interrupts.
 * @note Call with PRIMASK set. Leave clock setup to App A SystemInit.
 */
static void Bootloader_PrepareJump(void)
{
    /* ICTR reports the number of 32-IRQ groups minus one. */
    const uint32_t banks = (SCnSCB->ICTR & SCnSCB_ICTR_INTLINESNUM_Msk) + 1U;

    /************** 1. Stop boot peripherals **************/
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

    /**************** 2. Clear interrupts *****************/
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

    /************** 3. Restore memory access **************/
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
 * @brief Load and validate a single snapshot of the App A vector words.
 * @return boot_status_t : Context or vector error. Success never returns.
 * @note App A must clear the SRAM4 tag and unmask interrupts at startup.
 */
boot_status_t Bootloader_JumpToApp(void)
{
    const volatile uint32_t * const p_vectors =
        (const volatile uint32_t *)BOOT_APP_A_BASE;
    volatile uint32_t * const p_flag = (volatile uint32_t *)BOOT_JUMP_FLAG_ADDR;

    /************* 1. Check execution context *************/
    boot_status_t status = Bootloader_CheckContext();
    if (BOOT_OK != status)
    {
        return status;
    }

    /************* 2. Check the App A vectors *************/
    const uint32_t msp   = p_vectors[0U];
    const uint32_t reset = p_vectors[1U];

    status = Bootloader_CheckVectors(msp, reset);
    if (BOOT_OK != status)
    {
        return status;
    }

    /************** 3. Prepare for the jump ***************/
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

    /************** 4. Hand control to App A **************/
    /* Mark the bootloader handoff in SRAM4 for App A to detect and clear. */
    *p_flag   = BOOT_JUMP_MAGIC;

    /* Use App A vectors for exceptions. This does not change the PC. */
    SCB->VTOR = BOOT_APP_A_BASE;

    /* Complete the SRAM4 and VTOR writes before the branch. */
    __DSB();
    /* Synchronize instruction execution with the new vector table. */
    __ISB();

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
