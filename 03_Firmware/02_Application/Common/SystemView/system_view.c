/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file system_view.c
 *
 * @par dependencies
 * - system_view.h
 * - stddef.h
 * - stdint.h
 * - stm32h7xx_hal.h
 * - SEGGER_RTT.h
 * - SEGGER_SYSVIEW.h
 * - debug.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Trace both FreeRTOS kernels using one RTT control block and TIM2.
 *
 * Processing flow:
 *
 * CM7 configures its channel before releasing the startup lock. CM4 waits
 * for that release, requests the timer clock and sets up its own channel.
 * Connect each recorder to its local FreeRTOS instance before task creation.
 *
 * @version v1.0 2026-12-23
 *
 * @note 1 tab == 4 spaces! Keep the recorder state in core-local RAM.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "system_view.h"          /* Module header                            */

#if SYSTEM_VIEW_ENABLE
#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "SEGGER_RTT.h"           /* Middleware                               */
#include "SEGGER_SYSVIEW.h"

#include "debug.h"                /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define SYSTEM_VIEW_TIMEOUT_MS (100U)  /* CM7 startup wait limit.             */

/* Each core publishes readiness after checking its own RTT channel. */
volatile uint8_t g_system_view_ready = 0U;

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

/* SEGGER_SYSVIEW_FreeRTOS.c exports this table without a header declaration. */
extern const SEGGER_SYSVIEW_OS_API SYSVIEW_X_OS_TraceAPI;

/********************************* Declaring **********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Describe the current core and its events at each host connection.
 */
static void SystemView_SendDescription(void)
{
    SEGGER_SYSVIEW_SendSysDesc("N=CabinetGuard " SEGGER_SYSVIEW_CORE_NAME
                               ",D=STM32H757XIH6,O=FreeRTOS");
    SEGGER_SYSVIEW_SendSysDesc("I#15=SysTick");
    SEGGER_SYSVIEW_NameMarker(SYSTEM_VIEW_MARKER_LOOP, "Main loop work");
}

/**
 * @brief Register a fixed pair of RTT buffers for the calling core.
 * @retval 0  The local recorder is ready.
 * @retval -1 Shared resources or channel registration unavailable.
 */
int SystemView_Init(void)
{
    if (0U != g_system_view_ready)
    {
        return 0;
    }

    /************ 1. Wait for shared resources ************/
#if defined(CORE_CM4)
    if (!__HAL_RCC_HSEM_IS_CLK_ENABLED())
    {
        return -1;
    }

    const uint32_t start = HAL_GetTick();
    while (0U != HAL_HSEM_IsSemTaken(DEBUG_HSEM_ID))
    {
        if ((HAL_GetTick() - start) >= SYSTEM_VIEW_TIMEOUT_MS)
        {
            return -1;
        }
    }
    __DMB();
    __HAL_RCC_C2_TIM2_CLK_ENABLE();
#endif  /* CORE_CM4 */

    if ((0U == (TIM2->CR1 & TIM_CR1_CEN)) || ('S' != _SEGGER_RTT.acID[0]))
    {
        return -1;
    }

    /************ 2. Register the local channel ***********/
    SEGGER_SYSVIEW_Init(SEGGER_SYSVIEW_TIMESTAMP_FREQ, SystemCoreClock,
                        &SYSVIEW_X_OS_TraceAPI, SystemView_SendDescription);

    /* The vendor initializer returns void. Check both descriptors. */
    const unsigned int channel = SEGGER_SYSVIEW_RTT_CHANNEL;
    if ((NULL == _SEGGER_RTT.aUp[channel].pBuffer) ||
        (NULL == _SEGGER_RTT.aDown[channel].pBuffer) ||
        (0U == _SEGGER_RTT.aDown[channel].SizeOfBuffer) ||
        (SEGGER_SYSVIEW_RTT_BUFFER_SIZE !=
         _SEGGER_RTT.aUp[channel].SizeOfBuffer))
    {
        return -1;
    }

    /* Publish only after the local recorder is ready for task events. */
    __DMB();
    g_system_view_ready = 1U;
    return 0;
}

/**************************** Function Definitions ****************************/
#endif  /* SYSTEM_VIEW_ENABLE */
