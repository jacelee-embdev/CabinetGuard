/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_config.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief CM7 SOIP v2 identifiers, transfer limits and queue settings.
 *
 * Processing flow:
 *
 * Use the device and protocol names in GET_INFO replies.
 * Allow eight extra DATA bytes for the session token and image offset.
 * Exchange fixed-size blocks between tasks independently of frame size.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! The final firmware chunk may be shorter.
 *
 ******************************************************************************/

#ifndef __OTA_CONFIG_H__
#define __OTA_CONFIG_H__

/********************************** Defines ***********************************/

#define OTA_PROTOCOL_VERSION (0x02U)          /* Wire version.                */
#define OTA_PROTOCOL_NAME    "SOIP v2.0"      /* GET_INFO protocol.           */
#define OTA_DEVICE_CM7       "STM32H757-CM7"
#define OTA_DEVICE_CM4       "STM32H757-CM4"
#define OTA_BOOT_NAME        "APP-OTA-EEPROM" /* SOIP boot scheme identifier. */

#define OTA_CHUNK_BYTES       (512U)   /* Firmware per full DATA frame.       */
#define OTA_DATA_PREFIX_BYTES (8U)     /* Token and offset, four bytes each.  */
#define OTA_MAX_PAYLOAD_BYTES (1024U)  /* SOIP payload limit for any command. */

#define OTA_BLOCK_BYTES    (256U)  /* Data capacity of one queue item.        */
#define OTA_RX_QUEUE_DEPTH (4U)    /* Network to OTA, in blocks.              */
#define OTA_TX_QUEUE_DEPTH (2U)    /* OTA to network, in blocks.              */

#define OTA_IDLE_WAIT_MS   (100U)  /* Idle receive wait before reset check.   */
#define OTA_ACTIVE_WAIT_MS (20U)   /* Retry wait when the TX queue is full.   */
#define OTA_SESSION_TIMEOUT_MS (60000U)  /* Idle session lifetime.            */
#define OTA_CM4_TRANSFER_MS   (110000U)  /* Allow time to release the hold.   */
#define OTA_REBOOT_TIMEOUT_MS   (5000U)  /* Bound the final SEND_OK wait.     */
#define OTA_IMAGE_VERSION          (0U)  /* SOIP v2 has no version field.     */

/********************************** Defines ***********************************/

#endif  /* __OTA_CONFIG_H__ */
