/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file os_init.c
 *
 * @par dependencies
 * - os_init.h, stddef.h
 * - FreeRTOS.h, task.h, cmsis_os2.h
 * - main.h, heartbeat_task.h, cm4_heartbeat_ipc.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Create the CM4 heartbeat task and own its handle.
 *
 * Processing flow:
 *
 * Bind the SRAM4 publisher before the scheduler starts. Add a health
 * predicate here when CM4 business tasks need supervision.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Stack depth is measured in StackType_t elements.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "os_init.h"              /* Module header                            */

#include <stddef.h>               /* C standard library                       */

#include "FreeRTOS.h"             /* RTOS kernel and priority definitions     */
#include "task.h"
#include "cmsis_os2.h"

#include "main.h"                 /* CubeMX error handler                     */
#include "cm4_heartbeat_ipc.h"    /* User modules                             */
#include "heartbeat_task.h"       /* Business tasks                           */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define OS_HEARTBEAT_STACK_WORDS (256U)
#define OS_HEARTBEAT_PRIORITY    ((UBaseType_t)osPriorityNormal)

_Static_assert(OS_HEARTBEAT_PRIORITY < configMAX_PRIORITIES,
               "Heartbeat priority exceeds the FreeRTOS configuration");

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static TaskHandle_t sg_p_heartbeat = NULL;

/* Only the heartbeat task itself is monitored until workers are added. */
static heartbeat_config_t sg_config =
{
    .is_healthy = NULL,
    .publish    = CM4HeartbeatIPC_Publish,
};

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Create the CM4 heartbeat task once before scheduling starts.
 *
 * @return None.
 *
 * @note Call after kernel initialization. Creation failure is fatal.
 */
void OS_Init(void)
{
    if (NULL != sg_p_heartbeat)
    {
        return;
    }

    const BaseType_t result = xTaskCreate(Heartbeat_TaskEntry,
                                          "heartbeat",
                                          OS_HEARTBEAT_STACK_WORDS,
                                          &sg_config,
                                          OS_HEARTBEAT_PRIORITY,
                                          &sg_p_heartbeat);
    if (pdPASS != result)
    {
        Error_Handler();
    }
}

/**************************** Function Definitions ****************************/
