/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file hold_task.h
 * @brief Dedicated CM4 task for runtime hold requests from CM7.
 * @version v0.8.9 2026-12-31
 ******************************************************************************/

#ifndef __HOLD_TASK_H__
#define __HOLD_TASK_H__

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Service the hold mailbox independently of the heartbeat.
 * @param[in] p_argument : Unused FreeRTOS argument. Pass NULL.
 * @return None. The task runs until reset.
 */
void Hold_TaskEntry(void *p_argument);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

#endif  /* __HOLD_TASK_H__ */
