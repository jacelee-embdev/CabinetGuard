/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_manager.h
 *
 * @par dependencies
 * - stdbool.h, stddef.h, stdint.h, ota_protocol.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief CM7 OTA session and SOIP v2 command handling.
 *
 * Processing flow:
 *
 * Dispatch one complete request at a time. Poll during idle waits and
 * abort the writer before accepting input from a new TCP connection.
 * ERASE and DATA are synchronous. END_TRANSFER only checks completeness.
 *
 * @version v0.8.8 2026-12-31
 *
 * @note 1 tab == 4 spaces! Only the OTA task may call this module.
 *
 ******************************************************************************/

#ifndef __OTA_MANAGER_H__
#define __OTA_MANAGER_H__

/********************************** Includes **********************************/

#include <stdbool.h>              /* C standard library                       */
#include <stddef.h>
#include <stdint.h>

#include "ota_protocol.h"         /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef enum ota_state
{
    OTA_STATE_IDLE = 0,     /* No session.                                    */
    OTA_STATE_SESSION,      /* Target selected. Await ERASE.                  */
    OTA_STATE_ERASING,      /* Erase in progress.                             */
    OTA_STATE_READY,        /* Erased. Await START_TRANSFER.                  */
    OTA_STATE_RECEIVING,    /* Accept DATA until END_TRANSFER.                */
    OTA_STATE_READY_VERIFY, /* Transfer complete. Await VERIFY.               */
    OTA_STATE_VERIFIED,     /* Trial saved. Await SEND_OK.                    */
} ota_state_t;  /* CM7 update state */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Check whether a verified image is pending trial boot.
 * @return True after EEPROM write and readback, until the system resets.
 */
bool OTAManager_Verified(void);

/**
 * @brief Discard an uncommitted transfer without resetting the MCU.
 */
void OTAManager_Reset(void);

/**
 * @brief Expire the session during receive or transmit waits.
 */
void OTAManager_Poll(void);

/**
 * @brief Dispatch one validated SOIP request and prepare its reply payload.
 *
 * @param[in]  p_frame  : Request borrowed for the duration of this call.
 * @param[out] p_output : Separate storage for status and optional fields.
 * @param[in]  capacity : Available payload bytes, excluding header and CRC.
 *
 * @return uint16_t : Reply payload bytes, or zero for invalid arguments,
 *                    a response frame or insufficient reply space.
 */
uint16_t OTAManager_Handle(
                                    const ota_frame_t * const           p_frame,
                                    uint8_t           * const          p_output,
                                    size_t                             capacity
                                                                              );

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __OTA_MANAGER_H__ */
