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
 * @brief Declare the optional CM7 RTT test task.
 *
 * Processing flow:
 *
 * Forward W5500 commands to the network task. Exercise the CM4 hold
 * handshake with a bounded pause and confirm recovery by heartbeat.
 *
 * @version v0.8.9 2026-12-31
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
 * @note End commands with CR or LF. Network: w5500, net, tcp [open|close].
 *       CM4: cm4 hold, cm4 release, cm4 status, cm4 test.
 *       Manual holds and cm4 test release after three seconds.
 *       cm4 long holds for 12 s and verifies watchdog recovery.
 *       cm4 timeout deliberately triggers an IWDG1 reset unless released
 *       manually before its 12 s deadline. Use only on a test board.
 *       cm4 guard checks protection without erasing. cm4 info reports
 *       a debugger staging address and a boot record snapshot. Write the
 *       inactive slot binary at +8, its CRC32 at +4 and length at +0 last
 *       (little-endian words, 48 KiB maximum for this local test only).
 *       cm4 write a|b, cm4 crc a|b and cm4 abort a|b ERASE that slot and
 *       clear its old metadata. The last two inject CRC failure and abort.
 *       Reload before each test. No command selects a new boot slot.
 */
void Test_TaskEntry(void *p_argument);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __TEST_TASK_H__ */
