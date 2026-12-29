/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file boot_stub.c
 *
 * @par dependencies
 * - boot_stub.h
 * - stddef.h, stdint.h
 * - stm32h7xx.h
 * - flash_partition_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Validate the CM7 request and enter the selected CM4 image.
 *
 * Processing flow:
 *
 * Consume the SRAM4 tag, require an exact CM4 slot base and check the two
 * vector words. Report a failure to CM7 or branch with interrupts masked.
 * CM7 owns trial accounting and rollback.
 *
 * @version v0.8.6 2026-12-29
 *
 * @note 1 tab == 4 spaces! The stub runs before peripheral initialization.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "boot_stub.h"            /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

#include "stm32h7xx.h"            /* MCU SDK / HAL                            */

#include "flash_partition_mgr.h"  /* User modules                             */

/********************************** Includes **********************************/

#if !defined(CORE_CM4) || defined(CORE_CM7)
#error "Build the boot stub for CM4 only"
#endif  /* CORE_CM4 */

/**************************** Variable Definitions ****************************/

static volatile int32_t * const sg_p_status =
    (volatile int32_t *)BOOT_STUB_STATUS_ADDR;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Consume one request and transfer control using its checked vectors.
 *
 * @retval BOOT_STUB_INVALID_STATE Caller cannot switch stacks safely.
 * @retval BOOT_STUB_INVALID_PARAM Missing tag or invalid CM4 slot base.
 * @retval BOOT_STUB_INVALID_MSP   Unexpected initial stack pointer.
 * @retval BOOT_STUB_INVALID_RESET Invalid application reset vector.
 *
 * @note Only failures return. The CM4 app starts with PRIMASK set.
 */
static boot_stub_status_t BootStub_TryJump(void)
{
    /************** 1. Check the CPU context **************/
    const uint32_t control = __get_CONTROL();
    if ((0U != __get_IPSR()) ||
        (0U != (control & (CONTROL_nPRIV_Msk | CONTROL_SPSEL_Msk))))
    {
        return BOOT_STUB_INVALID_STATE;
    }

    /************* 2. Consume the CM7 request *************/
    volatile uint32_t * const p_magic =
        (volatile uint32_t *)BOOT_STUB_MAGIC_ADDR;
    if (BOOT_STUB_MAGIC != *p_magic)
    {
        return BOOT_STUB_INVALID_PARAM;
    }

    /* Pair with the CM7 barrier between the base and the valid tag.          */
    __DMB();
    const uint32_t base = *(const volatile uint32_t *)BOOT_STUB_BASE_ADDR;
    __DMB();
    *p_magic = 0U;
    __DSB();

    /*********** 3. Require an exact slot base ************/
    const flash_slot_t slot =
        FlashPartition_SlotFromAddress(FLASH_CORE_CM4, base);
    if (FLASH_SLOT_INVALID == slot)
    {
        return BOOT_STUB_INVALID_PARAM;
    }

    const flash_partition_t * const p_info =
        FlashPartition_GetInfo(FLASH_CORE_CM4, slot);
    if ((NULL == p_info) || (base != p_info->base))
    {
        return BOOT_STUB_INVALID_PARAM;
    }

    /******** 4. Validate a single vector snapshot ********/
    const volatile uint32_t * const p_vectors =
        (const volatile uint32_t *)(uintptr_t)base;
    const uint32_t msp   = p_vectors[0U];
    const uint32_t reset = p_vectors[1U];

    const flash_partition_status_t status =
        FlashPartition_CheckVectors(FLASH_CORE_CM4, slot, msp, reset);
    if (FLASH_PARTITION_ERROR_MSP == status)
    {
        return BOOT_STUB_INVALID_MSP;
    }
    if (FLASH_PARTITION_ERROR_RESET == status)
    {
        return BOOT_STUB_INVALID_RESET;
    }
    if (FLASH_PARTITION_OK != status)
    {
        return BOOT_STUB_INVALID_PARAM;
    }

    /*********** 5. Stop interrupts on CM4 only ***********/
    __disable_irq();
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;

    const uint32_t banks = (SCnSCB->ICTR & SCnSCB_ICTR_INTLINESNUM_Msk) + 1U;
    for (uint32_t index = 0U; index < banks; index++)
    {
        NVIC->ICER[index] = UINT32_MAX;
        NVIC->ICPR[index] = UINT32_MAX;
    }
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
    __DSB();
    __ISB();

    /*** 6. Install the application vectors and branch ****/
    __set_BASEPRI(0U);
    __set_FAULTMASK(0U);
    __set_CONTROL(0U);
    __ISB();

    SCB->VTOR = base;
    __DSB();
    __ISB();

    *sg_p_status = BOOT_STUB_JUMPING;
    __DSB();

    /* No stack accesses are allowed between loading MSP and branching.       */
    __asm volatile (
        "msr msp, %0\n"
        "bx %1\n"
        :
        : "r" (msp), "r" (reset)
        : "memory"
    );
    __builtin_unreachable();
}

/**
 * @brief Report stub progress and leave retry decisions to CM7.
 *
 * @return None. On failure the status remains readable until reset.
 */
void BootStub_Run(void)
{
    *sg_p_status = BOOT_STUB_READY;
    __DSB();

    const boot_stub_status_t error = BootStub_TryJump();
    *sg_p_status = (int32_t)error;
    __DSB();

    __disable_irq();
    for (;;)
    {
        __WFI();
    }
}

/**************************** Function Definitions ****************************/
