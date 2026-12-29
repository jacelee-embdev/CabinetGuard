/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file watchdog_task.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM7 watchdog task entry point.
 *
 * Processing flow:
 *
 * Monitor CM4 immediately after its boot reply. Apply the startup grace
 * period only to the CM7 default task.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Create exactly one instance from OS_Init.
 *
 ******************************************************************************/

#ifndef __WATCHDOG_TASK_H__
#define __WATCHDOG_TASK_H__

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Supervise both cores and confirm a healthy CM7 trial.
 *
 * @param[in] p_argument : Unused task argument. Pass NULL.
 *
 * @return None. This task runs until reset.
 */
void Watchdog_TaskEntry(void *p_argument);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __WATCHDOG_TASK_H__ */
