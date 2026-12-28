/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file os_init.c
 *
 * @par dependencies
 * - os_init.h, stddef.h
 * - FreeRTOS.h, task.h, cmsis_os2.h
 * - main.h, watchdog_task.h, test_task.h (test builds only)
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Create the CM7 business tasks and own their handles.
 *
 * Processing flow:
 *
 * Create the watchdog once after CubeMX has created the default task.
 * Add the optional RTT task in local test builds. Abort startup if a
 * configured task cannot be created.
 *
 * @version v0.8.5 2026-12-28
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
#include "watchdog_task.h"        /* Business tasks                           */
#if TEST_TASK_ENABLE
#include "test_task.h"
#endif  /* TEST_TASK_ENABLE */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define OS_WDG_STACK_WORDS (512U)  /* Includes the EEPROM confirmation path.  */
#define OS_WDG_PRIORITY    ((UBaseType_t)osPriorityRealtime)

_Static_assert(OS_WDG_PRIORITY < configMAX_PRIORITIES,
               "Watchdog priority exceeds the FreeRTOS configuration");

#if TEST_TASK_ENABLE
#define OS_TEST_STACK_WORDS (512U)  /* Command parsing, CRC and EEPROM.       */
#define OS_TEST_PRIORITY    ((UBaseType_t)osPriorityBelowNormal)

_Static_assert(OS_TEST_PRIORITY < OS_WDG_PRIORITY,
               "The test task must not preempt the watchdog");
#endif  /* TEST_TASK_ENABLE */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static TaskHandle_t sg_p_watchdog = NULL;
#if TEST_TASK_ENABLE
static TaskHandle_t sg_p_test = NULL;
#endif  /* TEST_TASK_ENABLE */

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Create CM7 business tasks before the scheduler starts.
 *
 * @return None.
 *
 * @note Call from MX_FREERTOS_Init after osKernelInitialize. Creation
 *       failure enters Error_Handler and leaves IWDG1 running.
 */
void OS_Init(void)
{
    if (NULL != sg_p_watchdog)
    {
        return;
    }

    const BaseType_t result = xTaskCreate(Watchdog_TaskEntry,
                                          "watchdog",
                                          OS_WDG_STACK_WORDS,
                                          NULL,
                                          OS_WDG_PRIORITY,
                                          &sg_p_watchdog);
    if (pdPASS != result)
    {
        Error_Handler();
    }

#if TEST_TASK_ENABLE
    const BaseType_t test_result = xTaskCreate(Test_TaskEntry,
                                               "test",
                                               OS_TEST_STACK_WORDS,
                                               NULL,
                                               OS_TEST_PRIORITY,
                                               &sg_p_test);
    if (pdPASS != test_result)
    {
        Error_Handler();
    }
#endif  /* TEST_TASK_ENABLE */
}

/**************************** Function Definitions ****************************/
