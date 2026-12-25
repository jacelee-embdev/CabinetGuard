/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file boot_config.h
 *
 * @par dependencies
 * - No external headers required.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Define the CM7 App A memory map and SRAM4 handoff word.
 *
 * Processing flow:
 *
 * Use the first two words of App A as the initial MSP and reset vector.
 * Write the handoff tag before branching. App A reads and clears it.
 *
 * @version v0.8.2 2026-12-25
 *
 * @note 1 tab == 4 spaces! Keep these addresses in sync with both CM7 images.
 *
 ******************************************************************************/

#ifndef __BOOT_CONFIG_H__
#define __BOOT_CONFIG_H__

/********************************** Defines ***********************************/

#define BOOT_APP_A_BASE       (0x08020000U)    /* Bank 1, sector 1.           */
#define BOOT_APP_A_SIZE_BYTES (384U * 1024U)   /* Sectors 1 through 3.        */
#define BOOT_APP_A_MSP        (0x20020000U)    /* App A linker stack top.     */

#define BOOT_JUMP_FLAG_ADDR   (0x3800F020U)    /* Reserved SRAM4 word.        */
#define BOOT_JUMP_MAGIC       (0xB00710ADU)    /* Bootloader handoff tag.     */

/********************************** Defines ***********************************/

#endif  /* __BOOT_CONFIG_H__ */
