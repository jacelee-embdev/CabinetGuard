/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file eeprom_layout.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Define the BL24C16F EEPROM layout for Bootloader and Application.
 *
 * Processing flow:
 *
 * Reserve the first two 256-byte blocks for duplicate boot records.
 * The user area from 0x0200 through 0x07FF is available for application
 * parameters.
 *
 * @version v0.8.5 2026-12-28
 *
 * @note 1 tab == 4 spaces! Keep both projects in sync. All offsets are
 *       byte addresses relative to the start of the EEPROM.
 *
 ******************************************************************************/

#ifndef __EEPROM_LAYOUT_H__
#define __EEPROM_LAYOUT_H__

/********************************** Defines ***********************************/

#define EEPROM_LAYOUT_MAGIC               (0x4E564D21UL) /* "NVM!" tag.       */
#define EEPROM_LAYOUT_VERSION             (1U)           /* Layout version.   */

#define EEPROM_BOOT_RECORD_COPY0_OFFSET   (0x0000U)      /* Boot record 0.    */
#define EEPROM_BOOT_RECORD_COPY1_OFFSET   (0x0100U)      /* Boot record 1.    */
#define EEPROM_BOOT_RECORD_COPY_BYTES     (256U)         /* Bytes per copy.   */

#define EEPROM_USER_BASE_OFFSET           (0x0200U)      /* User area start.  */
#define EEPROM_USER_FREE_OFFSET           EEPROM_USER_BASE_OFFSET

/********************************** Defines ***********************************/

#endif  /* __EEPROM_LAYOUT_H__ */
