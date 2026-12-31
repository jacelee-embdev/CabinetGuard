/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file cm4_hold_ipc.c
 *
 * @par dependencies
 * - cm4_hold_ipc.h, stm32h7xx_hal.h, FreeRTOS.h, task.h
 *
 * @brief Coordinate CM4 STOP and HSEM0 wakeup without changing boot sync.
 *
 * CM7 publishes a new sequence for each transition. CM4 arms the wake
 * source before acknowledging a hold and checks the request after every
 * wake. Only CM4 acknowledges release, including a cancelled request.
 *
 * @version v0.8.9 2026-12-31
 ******************************************************************************/

/********************************** Includes **********************************/

#include "cm4_hold_ipc.h"         /* Module header                            */

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#if defined(CORE_CM7)
#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"
#endif  /* CORE_CM7 */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define HOLD_REQUEST_BIT (1U)     /* Odd request numbers select STOP.         */

/* The shared RAM map reserves exactly two words at 0x3800F018..0x3800F01F. */
_Static_assert(0U == (CM4_HOLD_IPC_REQ_ADDR % sizeof(uint32_t)),
               "CM4 hold request must be word aligned");
_Static_assert(CM4_HOLD_IPC_ACK_ADDR ==
               CM4_HOLD_IPC_REQ_ADDR + sizeof(uint32_t),
               "CM4 hold acknowledgement must follow the request");
_Static_assert((CM4_HOLD_IPC_REQ_ADDR >= 0x3800F018U) &&
               (CM4_HOLD_IPC_ACK_ADDR + sizeof(uint32_t) <= 0x3800F020U),
               "CM4 hold mailbox overlaps boot data");

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static volatile uint32_t * const sg_p_request =
    (volatile uint32_t *)CM4_HOLD_IPC_REQ_ADDR;
static volatile uint32_t * const sg_p_ack =
    (volatile uint32_t *)CM4_HOLD_IPC_ACK_ADDR;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

#if defined(CORE_CM7)
void CM4HoldIPC_Init(void)
{
    *sg_p_request = 0U;
    *sg_p_ack     = 0U;
    __DSB();
}

bool CM4HoldIPC_IsHeld(void)
{
    const uint32_t request = *sg_p_request;
    if ((0U == (request & HOLD_REQUEST_BIT)) || (request != *sg_p_ack))
    {
        return false;
    }
    __DMB();
    return true;
}

cm4_hold_ipc_status_t CM4HoldIPC_Release(const uint32_t timeout_ms)
{
    if ((0U == timeout_ms) || (timeout_ms > INT32_MAX))
    {
        return CM4_HOLD_IPC_ERROR_PARAM;
    }

    /* Publish cancellation before signalling. Reuse an outstanding release. */
    const uint32_t request = *sg_p_request;
    const uint32_t release = request + (request & HOLD_REQUEST_BIT);
    *sg_p_request = release;
    __DSB();

    const uint32_t start = HAL_GetTick();
    while (release != *sg_p_ack)
    {
        if ((HAL_GetTick() - start) >= timeout_ms)
        {
            return CM4_HOLD_IPC_RELEASE_ERROR;
        }
        /* Retry lost wakeups without releasing a semaphore we do not own. */
        if (HAL_OK == HAL_HSEM_FastTake(CM4_HOLD_IPC_HSEM_ID))
        {
            HAL_HSEM_Release(CM4_HOLD_IPC_HSEM_ID, 0U);
        }
        vTaskDelay(1U);
    }
    __DMB();
    return CM4_HOLD_IPC_OK;
}

cm4_hold_ipc_status_t CM4HoldIPC_Request(const uint32_t timeout_ms)
{
    if ((0U == timeout_ms) || (timeout_ms > INT32_MAX))
    {
        return CM4_HOLD_IPC_ERROR_PARAM;
    }

    const uint32_t previous = *sg_p_request;
    if ((0U != (previous & HOLD_REQUEST_BIT)) || (previous != *sg_p_ack))
    {
        return CM4_HOLD_IPC_BUSY;
    }

    *sg_p_request = previous + 1U;
    __DSB();
    const uint32_t start = HAL_GetTick();
    while (!CM4HoldIPC_IsHeld())
    {
        if ((HAL_GetTick() - start) >= timeout_ms)
        {
            const cm4_hold_ipc_status_t status = CM4HoldIPC_Release(timeout_ms);
            return (CM4_HOLD_IPC_OK == status) ? CM4_HOLD_IPC_TIMEOUT : status;
        }
        vTaskDelay(1U);
    }
    return CM4_HOLD_IPC_OK;
}

#else
/**
 * @brief Publish ACK and execute STOP without further Bank 2 accesses.
 *
 * Both CM4 slot scripts copy .data* to executable SRAM at startup. Keep
 * this routine self-contained, including the wakeup retry path. D2 can
 * stay clocked for CM7 peripherals while CM4 itself sleeps.
 */
__attribute__((section(".data_cm4_stop"), noinline, noclone))
static void CM4HoldIPC_WaitInSRAM(const uint32_t request)
{
    __DSB();
    __ISB();
    *sg_p_ack = request;
    __DSB();
    while (request == *sg_p_request)
    {
        /* A release between the check and WFE leaves an event pending. */
        __WFE();
        HSEM->C2ICR = __HAL_HSEM_SEMID_TO_MASK(CM4_HOLD_IPC_HSEM_ID);
        NVIC_ClearPendingIRQ(HSEM2_IRQn);
        __DSB();
    }
    __DMB();
}

void CM4HoldIPC_Service(void)
{
    const uint32_t request = *sg_p_request;
    if (request == *sg_p_ack)
    {
        return;
    }
    __DMB();
    if (0U == (request & HOLD_REQUEST_BIT))
    {
        /* CM7 cancelled before this task saw the hold. */
        *sg_p_ack = request;
        __DSB();
        return;
    }

    /* No task switches or tick handlers between ACK and release. HSEM2
     * stays disabled in the NVIC. SEVONPEND turns its pending edge into
     * a wake event even when interrupts are masked. */
    const uint32_t mask = __HAL_HSEM_SEMID_TO_MASK(CM4_HOLD_IPC_HSEM_ID);
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    const uint32_t scr = SCB->SCR;
    const uint32_t systick = SysTick->CTRL;
    SysTick->CTRL = systick & ~SysTick_CTRL_ENABLE_Msk;
    HAL_SuspendTick();
    CLEAR_BIT(PWR->CPU2CR, PWR_CPU2CR_PDDS_D2);
    SET_BIT(SCB->SCR, SCB_SCR_SEVONPEND_Msk | SCB_SCR_SLEEPDEEP_Msk);
    __HAL_HSEM_CLEAR_FLAG(mask);
    NVIC_ClearPendingIRQ(HSEM2_IRQn);
    HAL_HSEM_ActivateNotification(mask);
    HAL_PWREx_ClearPendingEvent();

    CM4HoldIPC_WaitInSRAM(request);

    HAL_HSEM_DeactivateNotification(mask);
    __HAL_HSEM_CLEAR_FLAG(mask);
    NVIC_ClearPendingIRQ(HSEM2_IRQn);
    SCB->SCR = scr;
    HAL_ResumeTick();
    SysTick->CTRL = systick;
    __DSB();
    __set_PRIMASK(primask);

    /* The next request is forbidden until CM7 observes this even reply. */
    *sg_p_ack = request + 1U;
    __DSB();
}
#endif  /* CORE_CM7 */

/**************************** Function Definitions ****************************/
