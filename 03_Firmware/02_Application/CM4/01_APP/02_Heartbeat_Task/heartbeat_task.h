/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file heartbeat_task.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM4 runtime heartbeat task.
 *
 * Processing flow:
 *
 * Check application progress before publishing a heartbeat to CM7.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Startup confirmation uses a separate message.
 *
 ******************************************************************************/

#ifndef __HEARTBEAT_TASK_H__
#define __HEARTBEAT_TASK_H__

/********************************** Defines ***********************************/

/** Runtime checks and IPC operations supplied during initialization. */
typedef struct heartbeat_config
{
    int  (*is_healthy)(void);  /* Optional. Return 1 for healthy tasks.       */
    void (*publish)(void);     /* Advance the shared heartbeat counter once.  */
} heartbeat_config_t;

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Publish CM4 progress only when the health check succeeds.
 *
 * @param[in] p_argument : Pointer to a persistent heartbeat_config_t.
 *
 * @return None. The task runs until reset.
 *
 * @note The optional health check and publisher must be nonblocking.
 */
void Heartbeat_TaskEntry(void *p_argument);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __HEARTBEAT_TASK_H__ */
