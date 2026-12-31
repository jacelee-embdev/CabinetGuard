/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_protocol.h
 *
 * @par dependencies
 * - stddef.h, stdint.h
 * - ota_config.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief SOIP v2 commands, response codes and frame codec.
 *
 * Processing flow:
 *
 * Encode a request or response into caller-owned storage.
 * For TCP input, parse one frame at a time and process its payload
 * before removing the consumed prefix. Retain partial frames across reads.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! All multi-byte wire fields are little-endian.
 *
 ******************************************************************************/

#ifndef __OTA_PROTOCOL_H__
#define __OTA_PROTOCOL_H__

/********************************** Includes **********************************/

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

#include "ota_config.h"           /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define OTA_RESPONSE_MASK (0x80U)  /* Set bit 7 on replies.                   */
#define OTA_HEADER_BYTES  (8U)     /* Sync, version, command, sequence, size. */
#define OTA_CRC_BYTES     (2U)     /* CRC-16/CCITT-FALSE trailer.             */

#define OTA_MAX_FRAME_BYTES \
    (OTA_HEADER_BYTES + OTA_MAX_PAYLOAD_BYTES + OTA_CRC_BYTES)

/* GET_INFO uses the Qt wire values, distinct from the Flash core IDs. */
typedef enum ota_core
{
    OTA_CORE_CM7 = 0U,
    OTA_CORE_CM4 = 1U,
} ota_core_t;

typedef enum ota_command
{
    OTA_CMD_PING           = 0x01U,  /* Check connectivity.                   */
    OTA_CMD_GET_INFO       = 0x02U,  /* Query device and slot data.           */
    OTA_CMD_BEGIN_SESSION  = 0x03U,  /* Request a session token.              */
    OTA_CMD_ERASE          = 0x04U,  /* Erase the target slot.                */
    OTA_CMD_START_TRANSFER = 0x05U,  /* Declare image length and CRC32.       */
    OTA_CMD_DATA           = 0x06U,  /* Send a chunk and await its ACK.       */
    OTA_CMD_END_TRANSFER   = 0x07U,  /* End the image stream.                 */
    OTA_CMD_VERIFY         = 0x08U,  /* Verify the image and arm a trial.     */
    OTA_CMD_RESET          = 0x09U,  /* Request a system reset.               */
    OTA_CMD_ABORT          = 0x0AU,  /* Cancel the current session.           */
} ota_command_t;  /* SOIP request command */

typedef enum ota_status
{
    OTA_STATUS_OK          = 0x00U,  /* Command accepted.                     */
    OTA_STATUS_ERR_CRC     = 0x01U,  /* Frame checksum mismatch.              */
    OTA_STATUS_ERR_CMD     = 0x02U,  /* Unsupported command.                  */
    OTA_STATUS_ERR_STATE   = 0x03U,  /* Unexpected command order.             */
    OTA_STATUS_ERR_FLASH   = 0x04U,  /* Storage operation failed.             */
    OTA_STATUS_ERR_VERIFY  = 0x05U,  /* Image verification failed.            */
    OTA_STATUS_ERR_TIMEOUT = 0x06U,  /* Operation timed out.                  */
    OTA_STATUS_ERR_BUSY    = 0x07U,  /* Device busy.                          */
    OTA_STATUS_ERR_PARAM   = 0x08U,  /* Invalid command parameters.           */
    OTA_STATUS_ERR_SESSION = 0x09U,  /* Missing or invalid session.           */
    OTA_STATUS_ERR_ABORTED = 0x0AU,  /* Session aborted.                      */
} ota_status_t;  /* First SOIP reply payload byte */

typedef enum ota_protocol_status
{
    OTA_PROTOCOL_OK             =  0,  /* One complete frame.                 */
    OTA_PROTOCOL_NEED_MORE      =  1,  /* Keep the unconsumed suffix.         */
    OTA_PROTOCOL_ERROR_ARGUMENT = -1,  /* Invalid buffer or frame.            */
    OTA_PROTOCOL_ERROR_CAPACITY = -2,  /* Insufficient output space.          */
    OTA_PROTOCOL_ERROR_CRC      = -3,  /* CRC calculation failed.             */
} ota_protocol_status_t;  /* Local codec result */

typedef struct ota_frame
{
    const uint8_t *p_payload;  /* Borrowed payload, excluding the CRC.        */
    uint16_t   payload_bytes;  /* Number of payload bytes.                    */
    uint16_t        sequence;  /* Echo the request sequence in replies.       */
    uint8_t          command;  /* Raw byte, including the response bit.       */
} ota_frame_t;  /* In-memory frame view */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

/**
 * @brief Encode one SOIP request or reply, including its CRC16.
 *
 * @param[in]  p_frame   : Frame view. Only an empty payload may use NULL.
 * @param[out] p_output  : Writable frame storage.
 * @param[in]  capacity  : Available output bytes.
 * @param[out] p_written : Encoded byte count on success.
 *
 * @retval OTA_PROTOCOL_OK             Frame ready to send.
 * @retval OTA_PROTOCOL_ERROR_ARGUMENT Missing pointer or oversized payload.
 * @retval OTA_PROTOCOL_ERROR_CAPACITY Output buffer too small.
 * @retval OTA_PROTOCOL_ERROR_CRC      CRC calculation failed.
 *
 * @note All sequence and command values are representable. This lets the
 *       manager reply to unknown commands. Use separate descriptor, count
 *       and output storage. The payload itself may overlap the output.
 */
ota_protocol_status_t OTAProtocol_BuildFrame(
                                    const ota_frame_t * const           p_frame,
                                    uint8_t           * const          p_output,
                                    const size_t                       capacity,
                                    size_t            * const         p_written
                                                                              );

/**
 * @brief Find the first complete, valid SOIP v2 frame in a TCP byte stream.
 *
 * @param[in]  p_data     : Non-NULL, contiguous receive buffer.
 * @param[in]  available  : Number of readable bytes, possibly zero.
 * @param[out] p_frame    : Borrowed view, updated only on success.
 * @param[out] p_consumed : Prefix to discard on OK or NEED_MORE.
 *
 * @retval OTA_PROTOCOL_OK             One frame passed the CRC check.
 * @retval OTA_PROTOCOL_NEED_MORE      Append data after the retained suffix.
 * @retval OTA_PROTOCOL_ERROR_ARGUMENT Missing buffer or output pointer.
 * @retval OTA_PROTOCOL_ERROR_CRC      CRC calculation failed.
 *
 * @note Skip noise, bad versions, impossible lengths and corrupt frames.
 *       On success, finish using p_payload before reusing the input buffer.
 *       The count includes skipped bytes. Discard partial data on disconnect.
 */
ota_protocol_status_t OTAProtocol_TryParse(
                                    const uint8_t * const                p_data,
                                    const size_t                      available,
                                    ota_frame_t   * const               p_frame,
                                    size_t        * const            p_consumed
                                                                              );

/********************************* Declaring **********************************/

#endif  /* __OTA_PROTOCOL_H__ */
