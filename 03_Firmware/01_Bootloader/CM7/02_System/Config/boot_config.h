/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file boot_config.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Define the SRAM4 handoff word shared by CM7 App A and App B.
 *
 * Processing flow:
 *
 * The bootloader writes the tag before jumping to the selected slot.
 * Both CM7 images check and clear the same tag during startup.
 *
 * @version v0.8.5 2026-12-28
 *
 * @note 1 tab == 4 spaces! Keep the address and tag in sync with both images.
 *
 ******************************************************************************/

#ifndef __BOOT_CONFIG_H__
#define __BOOT_CONFIG_H__

/********************************** Defines ***********************************/

#define BOOT_JUMP_FLAG_ADDR   (0x3800F020U)    /* Reserved SRAM4 word.        */
#define BOOT_JUMP_MAGIC       (0xB00710ADU)    /* Bootloader handoff tag.     */

/********************************** Defines ***********************************/

#endif  /* __BOOT_CONFIG_H__ */
