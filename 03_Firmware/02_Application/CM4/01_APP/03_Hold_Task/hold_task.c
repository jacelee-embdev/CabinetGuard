/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file hold_task.c
 *
 * @par dependencies
 * - hold_task.h, FreeRTOS.h, task.h, cm4_hold_ipc.h
 *
 * @brief Service CM4 hold requests from a dedicated FreeRTOS task.
 * @version v0.8.9 2026-12-31
 ******************************************************************************/

/********************************** Includes **********************************/

#include "hold_task.h"            /* Module header                            */

#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"

#include "cm4_hold_ipc.h"         /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define HOLD_POLL_MS (10U)        /* Maximum nominal poll period.             */

_Static_assert(pdMS_TO_TICKS(HOLD_POLL_MS) > 0U, "Hold task must yield");

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

void Hold_TaskEntry(void * const p_argument)
{
    (void)p_argument;

    for (;;)
    {
        CM4HoldIPC_Service();
        vTaskDelay(pdMS_TO_TICKS(HOLD_POLL_MS));
    }
}

/**************************** Function Definitions ****************************/
