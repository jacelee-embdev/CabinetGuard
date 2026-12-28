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
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Connect the CM7 bootloader recorder to RTT and TIM2.
 *
 * Processing flow:
 *
 * Check TIM2 and RTT before registering the local channel. Publish the
 * ready flag only after the recorder has valid input and output buffers.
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

/********************************** Includes **********************************/

/**************************** Variable Definitions ****************************/

/* SysTick runs during HAL initialization, before the channels are valid. */
volatile uint8_t g_system_view_ready = 0U;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Describe the current core and its events at each host connection.
 *
 * @return None.
 */
static void SystemView_SendDescription(void)
{
    /************** 1. Identify the recorder **************/
    SEGGER_SYSVIEW_SendSysDesc("N=CabinetGuard " SEGGER_SYSVIEW_CORE_NAME
                               ",D=STM32H757XIH6");

    /********** 2. Name the interrupt and marker **********/
    SEGGER_SYSVIEW_SendSysDesc("I#15=SysTick");
    SEGGER_SYSVIEW_NameMarker(SYSTEM_VIEW_MARKER_LOOP, "Main loop work");
}

/**
 * @brief Register a fixed pair of RTT buffers for the calling core.
 *
 * @return int : Initialization result.
 * @retval 0  The local recorder is ready.
 * @retval -1 Shared resources or channel registration unavailable.
 */
int SystemView_Init(void)
{
    /********** 1. Check readiness and resources **********/
    if (0U != g_system_view_ready)
    {
        return 0;
    }

    if ((0U == (TIM2->CR1 & TIM_CR1_CEN)) || ('S' != _SEGGER_RTT.acID[0]))
    {
        return -1;
    }

    /************ 2. Register the local channel ***********/
    SEGGER_SYSVIEW_Init(SEGGER_SYSVIEW_TIMESTAMP_FREQ, SystemCoreClock,
                        NULL, SystemView_SendDescription);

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

    /********* 3. Allow SysTick to record events **********/
    __DMB();
    g_system_view_ready = 1U;
    return 0;
}

/**************************** Function Definitions ****************************/
#endif  /* SYSTEM_VIEW_ENABLE */
