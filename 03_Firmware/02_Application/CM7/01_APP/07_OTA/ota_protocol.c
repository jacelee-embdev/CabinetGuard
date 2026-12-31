/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_protocol.c
 *
 * @par dependencies
 * - ota_protocol.h
 * - stddef.h, stdint.h, string.h
 * - crc.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Encode and parse SOIP v2 frames without shared parser state.
 *
 * Processing flow:
 *
 * Frame layout: AA 55 | version | command | sequence | length | data | CRC.
 * Encode 16-bit fields low byte first. Checksum the version through the
 * last payload byte. Scan TCP input without moving the returned payload.
 *
 * @version v0.8.8 2026-12-30
 *
 * @note 1 tab == 4 spaces! The caller owns all buffers.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "ota_protocol.h"         /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <string.h>

#include "crc.h"                  /* Middleware                               */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define OTA_SOF0       (0xAAU)  /* First synchronization byte.                */
#define OTA_SOF1       (0x55U)  /* Second synchronization byte.               */
#define OTA_SYNC_BYTES (2U)     /* Prefix excluded from CRC16.                */

_Static_assert(OTA_MAX_PAYLOAD_BYTES <= UINT16_MAX,
               "SOIP payload length must fit in two bytes");
_Static_assert(OTA_CHUNK_BYTES + OTA_DATA_PREFIX_BYTES <= OTA_MAX_PAYLOAD_BYTES,
               "SOIP payload must hold a full DATA chunk");

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Serialize a frame and append its little-endian checksum.
 *
 * @param[in]  p_frame   : Command, sequence and optional payload.
 * @param[out] p_output  : Caller-owned frame storage.
 * @param[in]  capacity  : Writable bytes at p_output.
 * @param[out] p_written : Total frame length on success.
 *
 * @return ota_protocol_status_t : Validation, capacity or encoding result.
 */
ota_protocol_status_t OTAProtocol_BuildFrame(
                                    const ota_frame_t * const           p_frame,
                                    uint8_t           * const          p_output,
                                    const size_t                       capacity,
                                    size_t            * const         p_written
                                                                               )
{
    /******* 1. Validate the frame and output size ********/
    if ((NULL == p_frame) || (NULL == p_output) || (NULL == p_written) ||
        (p_frame->payload_bytes > OTA_MAX_PAYLOAD_BYTES) ||
        ((0U != p_frame->payload_bytes) && (NULL == p_frame->p_payload)))
    {
        return OTA_PROTOCOL_ERROR_ARGUMENT;
    }

    const size_t body_end = OTA_HEADER_BYTES + p_frame->payload_bytes;
    if (capacity < (body_end + OTA_CRC_BYTES))
    {
        return OTA_PROTOCOL_ERROR_CAPACITY;
    }

    /******* 2. Write the payload before the header *******/
    /* The caller may have staged the payload inside the output buffer. */
    if (0U != p_frame->payload_bytes)
    {
        (void)memmove(&p_output[OTA_HEADER_BYTES], p_frame->p_payload,
                      p_frame->payload_bytes);
    }

    p_output[0] =                                OTA_SOF0;
    p_output[1] =                                OTA_SOF1;
    p_output[2] =                    OTA_PROTOCOL_VERSION;
    p_output[3] =                        p_frame->command;
    p_output[4] =              (uint8_t)p_frame->sequence;
    p_output[5] =      (uint8_t)(p_frame->sequence >> 8U);
    p_output[6] =         (uint8_t)p_frame->payload_bytes;
    p_output[7] = (uint8_t)(p_frame->payload_bytes >> 8U);

    /******** 3. Append CRC16 and publish the size ********/
    uint16_t crc = 0U;
    const crc_status_t status = CRC_Calculate16CcittFalse(
        &p_output[OTA_SYNC_BYTES], body_end - OTA_SYNC_BYTES, &crc);
    if (CRC_STATUS_OK != status)
    {
        return OTA_PROTOCOL_ERROR_CRC;
    }

    p_output[body_end]      =             (uint8_t)crc;
    p_output[body_end + 1U] =     (uint8_t)(crc >> 8U);
    *p_written              = body_end + OTA_CRC_BYTES;
    return OTA_PROTOCOL_OK;
}

/**
 * @brief Scan for a valid frame and retain any incomplete trailing frame.
 *
 * @param[in]  p_data     : Read-only receive buffer.
 * @param[in]  available  : Buffered byte count.
 * @param[out] p_frame    : View into the original bytes on success.
 * @param[out] p_consumed : Bytes to release after handling the result.
 *
 * @return ota_protocol_status_t : OK, NEED_MORE or a local error.
 */
ota_protocol_status_t OTAProtocol_TryParse(
                                    const uint8_t * const                p_data,
                                    const size_t                      available,
                                    ota_frame_t   * const               p_frame,
                                    size_t        * const            p_consumed
                                                                               )
{
    /******* 1. Check the input and output pointers *******/
    if ((NULL == p_data) || (NULL == p_frame) || (NULL == p_consumed))
    {
        return OTA_PROTOCOL_ERROR_ARGUMENT;
    }

    /***** 2. Scan without consuming a partial header *****/
    size_t start = 0U;
    for (; start < available; ++start)
    {
        const uint8_t * const p_head    =    &p_data[start];
        const size_t          remaining = available - start;

        if ((OTA_SOF0 != p_head[0]) ||
            ((remaining >= 2U) && (OTA_SOF1 != p_head[1])) ||
            ((remaining >= 3U) && (OTA_PROTOCOL_VERSION != p_head[2])))
        {
            continue;
        }
        if (remaining < OTA_HEADER_BYTES)
        {
            break;
        }

        /********* 3. Check the length and CRC16 **********/
        const uint16_t length =
            (uint16_t)(p_head[6] | ((uint16_t)p_head[7] << 8U));
        if (length > OTA_MAX_PAYLOAD_BYTES)
        {
            continue;
        }

        const size_t body_end = OTA_HEADER_BYTES + length;
        const size_t total    =  body_end + OTA_CRC_BYTES;
        if (remaining < total)
        {
            break;
        }

        uint16_t crc = 0U;
        const crc_status_t status = CRC_Calculate16CcittFalse(
            &p_head[OTA_SYNC_BYTES], body_end - OTA_SYNC_BYTES, &crc);
        if (CRC_STATUS_OK != status)
        {
            return OTA_PROTOCOL_ERROR_CRC;
        }

        const uint16_t received = (uint16_t)(
            p_head[body_end] | ((uint16_t)p_head[body_end + 1U] << 8U));
        if (received != crc)
        {
            /* A damaged length may hide the next header inside this frame. */
            continue;
        }

        /************ 4. Return one frame view ************/
        const uint16_t sequence =
            (uint16_t)(p_head[4] | ((uint16_t)p_head[5] << 8U));

        p_frame->command       =                 p_head[3];
        p_frame->sequence      =                  sequence;
        p_frame->payload_bytes =                    length;
        p_frame->p_payload     = &p_head[OTA_HEADER_BYTES];
        *p_consumed            =             start + total;
        return OTA_PROTOCOL_OK;
    }

    *p_consumed = start;
    return OTA_PROTOCOL_NEED_MORE;
}

/**************************** Function Definitions ****************************/
