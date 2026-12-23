/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file elog_init.c
 *
 * @par dependencies
 * - elog_init.h
 * - stddef.h
 * - stdint.h
 * - elog.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Configure synchronous EasyLogger output on the calling core.
 *
 * Processing flow:
 *
 * Initialize the local logger and apply the same format to all levels.
 * Start logging after the shared debug output is available.
 *
 * @version v1.0 2026-12-22
 *
 * @note 1 tab == 4 spaces! elog_start emits a startup record.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "elog_init.h"            /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

#include "elog.h"                 /* Middleware                               */

/********************************** Includes **********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Initialize this core's logger and enable synchronous output.
 * @retval 0  The logger is ready.
 * @retval -1 EasyLogger initialization failed.
 * @note Call after Debug_Init and outside the HSEM1 critical section.
 */
int Elog_Init(void)
{
    /*********** 1. Initialize the local logger ***********/
    const ElogErrCode result = elog_init();
    if (ELOG_NO_ERR != result)
    {
        return -1;
    }

    /*********** 2. Configure the record format ***********/
    const size_t format = ELOG_FMT_TIME | ELOG_FMT_LVL  | ELOG_FMT_TAG |
                          ELOG_FMT_DIR  | ELOG_FMT_LINE | ELOG_FMT_FUNC;

    for (uint8_t level = 0U; level < ELOG_LVL_TOTAL_NUM; level++)
    {
        elog_set_fmt(level, format);
    }

    /************ 3. Start synchronous output *************/
    elog_start();
    return 0;
}

/**************************** Function Definitions ****************************/
