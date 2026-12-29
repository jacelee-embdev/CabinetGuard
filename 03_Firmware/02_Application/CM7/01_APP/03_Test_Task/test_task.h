/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file test_task.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the optional CM7 W5500 test task.
 *
 * Processing flow:
 *
 * Forward commands from RTT terminal zero to the network task queue.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Exclude this task from production builds.
 *
 ******************************************************************************/

#ifndef __TEST_TASK_H__
#define __TEST_TASK_H__

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Consume local CM7 test commands from RTT terminal zero.
 *
 * @param[in] p_argument : Unused FreeRTOS argument. Pass NULL.
 *
 * @return None. The task runs until reset.
 *
 * @note End "w5500", "net", "tcp", "tcp open" or "tcp close" with CR or LF.
 */
void Test_TaskEntry(void *p_argument);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __TEST_TASK_H__ */
