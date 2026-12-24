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

/********************************** Includes **********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Use the debug output already initialized by this core.
 * @retval ELOG_NO_ERR No additional hardware setup is required.
 */
ElogErrCode elog_port_init(void)
{
    return ELOG_NO_ERR;
}

/**
 * @brief Leave the shared debug output available to printf.
 * @retval ELOG_NO_ERR The port owns no hardware resources.
 */
ElogErrCode elog_port_deinit(void)
{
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
 * @note Each core has one main-loop writer and its own formatting buffer.
 *       Debug_Write handles inter-core exclusion with HSEM1.
 */
void elog_port_output_lock(void)
{
    /* No per-core lock is needed in the bare-metal main loop.                */
}

/**
 * @brief Match the empty per-core lock hook.
 */
void elog_port_output_unlock(void)
{
    /* No local lock to release.                                              */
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
