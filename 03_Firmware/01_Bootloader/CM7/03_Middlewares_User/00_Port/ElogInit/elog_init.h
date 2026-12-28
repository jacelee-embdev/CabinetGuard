/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file elog_init.h
 *
 * @par dependencies
 * - No external headers required.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the per-core EasyLogger startup interface.
 *
 * Processing flow:
 *
 * Set up debug output first, then start EasyLogger once on each core.
 *
 * @version v1.0 2026-12-22
 *
 * @note 1 tab == 4 spaces! CM7 must release HSEM1 before startup logging.
 *
 ******************************************************************************/

#ifndef __ELOG_INIT_H__
#define __ELOG_INIT_H__

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Initialize the local EasyLogger instance after Debug_Init.
 * @retval 0  The logger is ready.
 * @retval -1 EasyLogger initialization failed.
 * @note Call once per core. The first log is emitted by elog_start.
 */
int Elog_Init(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __ELOG_INIT_H__ */
