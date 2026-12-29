/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file heartbeat_task.c
 *
 * @par dependencies
 * - heartbeat_task.h, stddef.h
 * - FreeRTOS.h, task.h, main.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Report CM4 runtime health independently of the default task.
 *
 * Processing flow:
 *
 * Sample application health every two seconds. Leave the shared counter
 * unchanged on failure so CM7 can detect a stalled CM4.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! The CM7 watchdog owns the timeout policy.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "heartbeat_task.h"       /* Module header                            */

#include <stddef.h>               /* C standard library                       */

#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"

#include "main.h"                 /* CubeMX error handler                     */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define HEARTBEAT_PERIOD_MS (2000U)

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Publish CM4 progress only when the health check succeeds.
 *
 * @param[in] p_argument : Pointer to a persistent heartbeat_config_t.
 *
 * @return None. The task runs until reset.
 *
 * @note The optional health check and publisher must be nonblocking.
 */
void Heartbeat_TaskEntry(void * const p_argument)
{
    const heartbeat_config_t * const p_config = p_argument;
    if ((NULL == p_config) || (NULL == p_config->publish))
    {
        Error_Handler();
        return;
    }

    const TickType_t period = pdMS_TO_TICKS(HEARTBEAT_PERIOD_MS);
    TickType_t wake = xTaskGetTickCount();
    for (;;)
    {
        vTaskDelayUntil(&wake, period);

        /* Skip missed periods after a long pause. Never replay old beats. */
        const TickType_t now = xTaskGetTickCount();
        if ((now - wake) >= period)
        {
            wake = now;
        }

        if ((NULL == p_config->is_healthy) || (1 == p_config->is_healthy()))
        {
            p_config->publish();
        }
    }
}

/**************************** Function Definitions ****************************/
