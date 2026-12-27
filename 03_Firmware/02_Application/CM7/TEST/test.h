/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file test.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Destructive BL24C16F tests for the CM7 application.
 *
 * Processing flow:
 *
 * Build with EEPROM_TEST=1 and call Test_Run once before scheduling.
 * Monitor the EEPROMTest log until the suite finishes.
 *
 * @date 2026-12-27
 *
 * @note 1 tab == 4 spaces! Every test boot overwrites the entire EEPROM.
 *
 ******************************************************************************/

#ifndef __TEST_H__
#define __TEST_H__

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Probe the EEPROM once and launch the destructive driver tests.
 *
 * Processing steps:
 * 1. Check the device and the first byte before scheduling.
 * 2. Create the task that runs the remaining tests under FreeRTOS.
 *
 * @return None. EasyLogger reports PASS or FAIL for this boot.
 *
 * @note Call once after I2C4 and logging setup, before scheduler startup.
 *       The test overwrites all 2048 bytes without restoring them.
 */
void Test_Run(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __TEST_H__ */
