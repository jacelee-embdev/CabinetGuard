/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_task.h
 *
 * @par dependencies
 * - stdbool.h, stdint.h
 * - ota_config.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Exchange SOIP stream blocks between the CM7 network and OTA tasks.
 *
 * Processing flow:
 *
 * Initialize both queues before starting the scheduler. The network task
 * posts TCP input, takes replies and reports connection loss. The OTA task
 * processes frames and discards partial data across connection boundaries.
 *
 * @version v0.8.8 2026-12-31
 *
 * @note 1 tab == 4 spaces! The network task owns the W5500.
 *
 ******************************************************************************/

#ifndef __OTA_TASK_H__
#define __OTA_TASK_H__

/********************************** Includes **********************************/

#include <stdbool.h>              /* C standard library                       */
#include <stdint.h>

#include "ota_config.h"           /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef struct ota_block
{
    uint16_t                length;  /* Valid bytes in this block.            */
    uint8_t  data[OTA_BLOCK_BYTES];  /* Owned copy of the stream bytes.       */
    bool              reboot_reply;  /* TX only: wait for hardware SEND_OK.   */
} ota_block_t;  /* One queue item */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Create both static queues once before either task can run.
 * @retval 0  Both queues are ready.
 * @retval -1 Queue creation failed.
 */
int OTA_InitQueues(void);

/**
 * @brief Check for space before the network task reads from the socket.
 * @return True if the sole RX producer can post one block without waiting.
 */
bool OTA_CanReceive(void);

/**
 * @brief Copy one block from the network task without blocking.
 * @param[in] p_block : Input with 1 to OTA_BLOCK_BYTES valid bytes.
 * @retval 0  The queue owns a copy.
 * @retval -1 Invalid block or queue unavailable.
 */
int OTA_PostRx(const ota_block_t * const p_block);

/**
 * @brief Take one reply without waiting. Only the network task calls this.
 * @param[out] p_block : Reply storage, updated only on success.
 * @return True if a reply was copied. Keep it until sent or disconnected.
 */
bool OTA_TakeTx(ota_block_t * const p_block);

/**
 * @brief Report SEND_OK for the complete, marked reboot reply.
 * @note Only the network task may signal completion.
 */
void OTA_NotifyReplySent(void);

/**
 * @brief Stop queue traffic until the OTA task clears the old stream.
 * @note Call from the network task on every socket close.
 */
void OTA_NotifyDisconnect(void);

/**
 * @brief Run the CM7 OTA task.
 * @param[in] p_argument : Unused. Pass NULL.
 * @return None. The task runs until reset.
 */
void OTA_TaskEntry(void * const p_argument);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __OTA_TASK_H__ */
