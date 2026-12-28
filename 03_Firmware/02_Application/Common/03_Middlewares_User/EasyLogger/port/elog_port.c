/*
 * This file is part of the EasyLogger Library.
 *
 * Copyright (c) 2015, Armink, <armink.ztl@gmail.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * 'Software'), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED 'AS IS', WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * Function: Portable interface for each platform.
 * Created on: 2015-04-28
 */

/********************************** Includes **********************************/

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <stdio.h>

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "elog.h"                 /* Middleware                               */

#include "debug.h"                /* User modules                             */

/* CM7 and CM4 can migrate to FreeRTOS independently. */
#if __has_include("FreeRTOSConfig.h")
#define ELOG_PORT_USE_FREERTOS
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "main.h"

#if (configUSE_MUTEXES != 1) || (configSUPPORT_DYNAMIC_ALLOCATION != 1) || \
    (INCLUDE_xTaskGetSchedulerState != 1) || (INCLUDE_vTaskSuspend != 1)
#error "EasyLogger requires dynamic mutexes, scheduler state and indefinite waits"
#endif
#endif

/********************************** Includes **********************************/

#ifdef ELOG_PORT_USE_FREERTOS
static SemaphoreHandle_t sg_elog_mutex = NULL;
#endif

/**************************** Function Definitions ****************************/

/**
 * @brief Use the debug output already initialized by this core.
 * @retval ELOG_NO_ERR No additional hardware setup is required.
 */
ElogErrCode elog_port_init(void)
{
#ifdef ELOG_PORT_USE_FREERTOS
    sg_elog_mutex = xSemaphoreCreateMutex();
    if (NULL == sg_elog_mutex)
    {
        Error_Handler();
    }
#endif

    return ELOG_NO_ERR;
}

/**
 * @brief Leave the shared debug output available to printf.
 * @retval ELOG_NO_ERR The port owns no hardware resources.
 */
ElogErrCode elog_port_deinit(void)
{
#ifdef ELOG_PORT_USE_FREERTOS
    if (NULL != sg_elog_mutex)
    {
        vSemaphoreDelete(sg_elog_mutex);
        sg_elog_mutex = NULL;
    }
#endif

    return ELOG_NO_ERR;
}

/**
 * @brief Submit a complete record under one Debug_Write lock.
 * @param[in] p_log : Formatted bytes without a required NUL terminator.
 * @param[in] size  : Number of bytes supplied by EasyLogger.
 * @note Drop failed records without recursively logging the error.
 */
void elog_port_output(const char * const p_log, const size_t size)
{
    if ((NULL == p_log) || (0U == size))
    {
        return;
    }

    const int written = Debug_Write(p_log, size);
    if ((written < 0) || ((size_t)written != size))
    {
        return;
    }
}

/**
 * @brief Keep interrupts enabled so the HAL tick can advance during output.
 * @note Each core protects its own formatting buffer after scheduling starts.
 *       Debug_Write handles inter-core exclusion with HSEM1.
 */
void elog_port_output_lock(void)
{
#ifdef ELOG_PORT_USE_FREERTOS
    const BaseType_t scheduler_state = xTaskGetSchedulerState();

    if (taskSCHEDULER_NOT_STARTED == scheduler_state)
    {
        return;
    }

    if (taskSCHEDULER_RUNNING != scheduler_state)
    {
        Error_Handler();
    }

    if (pdTRUE != xSemaphoreTake(sg_elog_mutex, portMAX_DELAY))
    {
        Error_Handler();
    }
#else
    /* No per-core lock is needed in the bare-metal main loop.                */
#endif
}

/**
 * @brief Release the per-core lock after output.
 */
void elog_port_output_unlock(void)
{
#ifdef ELOG_PORT_USE_FREERTOS
    if (taskSCHEDULER_NOT_STARTED == xTaskGetSchedulerState())
    {
        return;
    }

    if (pdTRUE != xSemaphoreGive(sg_elog_mutex))
    {
        Error_Handler();
    }
#else
    /* No local lock to release.                                              */
#endif
}

/**
 * @brief Format this core's HAL tick as seconds and milliseconds.
 * @return Core-local time string or an empty string on formatting failure.
 */
const char *elog_port_get_time(void)
{
    static char s_time[16U];

    const uint32_t tick_ms = HAL_GetTick();
    const int count = snprintf(s_time, sizeof(s_time), "%lu.%03lu",
                               (unsigned long)(tick_ms / 1000U),
                               (unsigned long)(tick_ms % 1000U));
    if ((count < 0) || ((size_t)count >= sizeof(s_time)))
    {
        return "";
    }

    return s_time;
}

/**
 * @brief Get the process description.
 * @return Empty string for a bare-metal target.
 */
const char *elog_port_get_p_info(void)
{
    return "";
}

/**
 * @brief Get the thread description.
 * @return Empty string for a bare-metal target.
 */
const char *elog_port_get_t_info(void)
{
    return "";
}

/**************************** Function Definitions ****************************/
