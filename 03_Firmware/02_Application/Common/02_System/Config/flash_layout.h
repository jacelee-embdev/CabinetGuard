/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file flash_layout.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Define the internal Flash layout and initial stack for each core.
 *
 * Processing flow:
 *
 * Reserve sector 0 for the boot entry and sector 4 for future use.
 * Assign sectors 1..3 to slot A and sectors 5..7 to slot B in each bank.
 *
 * @version v0.8.3 2026-12-25
 *
 * @note 1 tab == 4 spaces! Keep in sync with both cores and the linker scripts.
 *
 ******************************************************************************/

#ifndef __FLASH_LAYOUT_H__
#define __FLASH_LAYOUT_H__

/********************************** Defines ***********************************/

#define FLASH_PARTITION_SECTOR_BYTES (128U * 1024U)   /* Physical erase unit. */

/* Each application slot spans three consecutive erase sectors. */
#define FLASH_PARTITION_SLOT_BYTES   (3U * FLASH_PARTITION_SECTOR_BYTES)

#define FLASH_CM7_BOOT_BASE          (0x08000000U)  /* Bootloader entry.      */
#define FLASH_CM7_APP_A_BASE         (0x08020000U)  /* App A vectors.         */
#define FLASH_CM7_RESERVE_BASE       (0x08080000U)  /* Reserved sector 4.     */
#define FLASH_CM7_APP_B_BASE         (0x080A0000U)  /* App B vectors.         */
#define FLASH_CM7_INITIAL_MSP        (0x20020000U)  /* DTCM stack top.        */

#define FLASH_CM4_STUB_BASE          (0x08100000U)  /* CM4 stub vectors.      */
#define FLASH_CM4_APP_A_BASE         (0x08120000U)  /* App A vectors.         */
#define FLASH_CM4_RESERVE_BASE       (0x08180000U)  /* Reserved sector 4.     */
#define FLASH_CM4_APP_B_BASE         (0x081A0000U)  /* App B vectors.         */
#define FLASH_CM4_INITIAL_MSP        (0x10048000U)  /* CM4 stack top.         */

/********************************** Defines ***********************************/

#endif  /* __FLASH_LAYOUT_H__ */
