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
 * @brief Declare the optional CM7 local upgrade test task.
 *
 * Processing flow:
 *
 * Create one instance from OS_Init in test builds. Both application
 * slots must already contain locally programmed firmware.
 *
 * @version v0.8.5 2026-12-28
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
 * @note Terminate each command with CR or LF. Type "status" to inspect
 *       the running slot, "upgrade B <bytes> 0x<crc32> <version>" to test
 *       the other slot, or "fail" during a trial to stop feeding IWDG1.
 */
void Test_TaskEntry(void *p_argument);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __TEST_TASK_H__ */
