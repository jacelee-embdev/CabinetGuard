/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file os_init.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM4 application task initializer.
 *
 * Processing flow:
 *
 * Create application tasks after kernel initialization.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! CubeMX owns the default task.
 *
 ******************************************************************************/

#ifndef __OS_INIT_H__
#define __OS_INIT_H__

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Create the CM4 heartbeat task once before scheduling starts.
 *
 * @return None.
 *
 * @note Call after kernel initialization. Creation failure is fatal.
 */
void OS_Init(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __OS_INIT_H__ */
