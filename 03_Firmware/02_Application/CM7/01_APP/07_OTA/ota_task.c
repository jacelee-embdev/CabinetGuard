/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_task.c
 *
 * @par dependencies
 * - ota_task.h, stdatomic.h, stdbool.h, stddef.h, stdint.h, string.h
 * - stm32h7xx.h, FreeRTOS.h, task.h, queue.h, debug.h, elog.h
 * - ota_protocol.h, ota_manager.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Reassemble SOIP requests and queue session replies on CM7.
 *
 * Processing flow:
 *
 * Receive copied TCP blocks, process complete frames in order and keep
 * any incomplete suffix. Stop accepting input while a reply waits for
 * space. Clear partial data on disconnect. After committing a trial, wait
 * for the tagged response to reach SEND_OK or the reboot deadline.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! The watchdog task initializes EasyLogger first.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "ota_task.h"             /* Module header                            */

#include <stdatomic.h>            /* C standard library                       */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "stm32h7xx.h"            /* MCU SDK / HAL                            */

#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"
#include "queue.h"

#include "debug.h"                /* Middleware                               */
#if DEBUG_LOG_ENABLE
#define LOG_TAG "OTA"             /* EasyLogger task tag.                     */
#include "elog.h"
#endif  /* DEBUG_LOG_ENABLE */

#include "ota_protocol.h"         /* User modules                             */
#include "ota_manager.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

_Static_assert((pdMS_TO_TICKS(OTA_IDLE_WAIT_MS) > 0U) &&
               (pdMS_TO_TICKS(OTA_ACTIVE_WAIT_MS) > 0U), "Invalid queue wait");
_Static_assert(pdMS_TO_TICKS(OTA_REBOOT_TIMEOUT_MS) >
               pdMS_TO_TICKS(OTA_IDLE_WAIT_MS), "Invalid reboot deadline");
_Static_assert((OTA_RX_QUEUE_DEPTH > 0U) && (OTA_TX_QUEUE_DEPTH > 0U),
               "Both OTA queues need storage");
_Static_assert((OTA_BLOCK_BYTES >= OTA_HEADER_BYTES + 1U + OTA_CRC_BYTES) &&
               (OTA_BLOCK_BYTES <= UINT16_MAX), "Invalid OTA block size");

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static StaticQueue_t sg_rx_queue;
static StaticQueue_t sg_tx_queue;
static ota_block_t sg_rx_storage[OTA_RX_QUEUE_DEPTH];
static ota_block_t sg_tx_storage[OTA_TX_QUEUE_DEPTH];

static QueueHandle_t sg_p_rx = NULL;
static QueueHandle_t sg_p_tx = NULL;

/* Network sets this flag. Only the OTA task clears it after draining. */
static atomic_bool sg_reset = false;

/* One durable commit per boot. Neither retries nor FIN restart this timer. */
static atomic_bool sg_reply_sent = false;
static TickType_t  sg_commit_tick = 0U;

/* Only OTA touches the partial frame and the appended input block. */
static uint8_t sg_stream[OTA_MAX_FRAME_BYTES - 1U + OTA_BLOCK_BYTES];
static size_t sg_used = 0U;

/* Single writer. The TX queue copies the block before it is reused. */
static ota_block_t sg_reply;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Create the RX and TX queues before the scheduler starts.
 * @retval 0  Both queues are ready.
 * @retval -1 Initialization failed without publishing either queue.
 */
int OTA_InitQueues(void)
{
    if (NULL != sg_p_rx)
    {
        return 0;
    }

    const QueueHandle_t p_rx = xQueueCreateStatic(
        OTA_RX_QUEUE_DEPTH, sizeof(ota_block_t),
        (uint8_t *)sg_rx_storage, &sg_rx_queue);
    if (NULL == p_rx)
    {
        return -1;
    }

    const QueueHandle_t p_tx = xQueueCreateStatic(
        OTA_TX_QUEUE_DEPTH, sizeof(ota_block_t),
        (uint8_t *)sg_tx_storage, &sg_tx_queue);
    if (NULL == p_tx)
    {
        vQueueDelete(p_rx);
        return -1;
    }

    sg_p_rx = p_rx;
    sg_p_tx = p_tx;
    return 0;
}

/**
 * @brief Let TCP retain the next bytes when no RX slot is available.
 * @return True if the network task can read and post one block.
 */
bool OTA_CanReceive(void)
{
    return (NULL != sg_p_rx) && !atomic_load(&sg_reset) &&
           (0U != uxQueueSpacesAvailable(sg_p_rx));
}

/**
 * @brief Post TCP input by value from the sole network producer.
 * @param[in] p_block : Nonempty block with a bounded byte count.
 * @retval 0  Block copied.
 * @retval -1 Invalid block or unavailable queue.
 */
int OTA_PostRx(const ota_block_t * const p_block)
{
    if ((NULL == p_block) || (0U == p_block->length) ||
        (p_block->length > OTA_BLOCK_BYTES) || (NULL == sg_p_rx) ||
        atomic_load(&sg_reset))
    {
        return -1;
    }
    return (pdPASS == xQueueSend(sg_p_rx, p_block, 0U)) ? 0 : -1;
}

/**
 * @brief Take the next reply for transmission on the current connection.
 * @param[out] p_block : Network-owned storage for a complete reply.
 * @return True if a reply was copied.
 */
bool OTA_TakeTx(ota_block_t * const p_block)
{
    return (NULL != p_block) && (NULL != sg_p_tx) &&
           !atomic_load(&sg_reset) &&
           (pdPASS == xQueueReceive(sg_p_tx, p_block, 0U));
}

/**
 * @brief Confirm the final fragment of a committed response.
 */
void OTA_NotifyReplySent(void)
{
    atomic_store(&sg_reply_sent, true);
}

/**
 * @brief Poll even under TX backpressure or after disconnect.
 */
static void OTA_Poll(void)
{
    if (!OTAManager_Verified())
    {
        OTAManager_Poll();
        return;
    }

    const TickType_t elapsed = xTaskGetTickCount() - sg_commit_tick;
    if (atomic_load(&sg_reply_sent) ||
        (elapsed >= pdMS_TO_TICKS(OTA_REBOOT_TIMEOUT_MS)))
    {
        NVIC_SystemReset();
    }
}

/**
 * @brief Gate both queues even if the OTA task is blocked on a full TX queue.
 */
void OTA_NotifyDisconnect(void)
{
    atomic_store(&sg_reset, true);
}

/**
 * @brief Dispatch a request and frame its reply in the same TX block.
 * @param[in] p_frame : Validated request borrowed from the stream buffer.
 * @note The network task can drain TX even while RX is full.
 */
static void OTA_Reply(const ota_frame_t * const p_frame)
{
    const bool committed = OTAManager_Verified();
    uint8_t * const p_payload = &sg_reply.data[OTA_HEADER_BYTES];
    const uint16_t length = OTAManager_Handle(
        p_frame, p_payload, sizeof(sg_reply.data) - OTA_HEADER_BYTES -
                            OTA_CRC_BYTES);
    if (0U == length)
    {
        return;
    }

    /* Arm before encoding: even a lost reply cannot strand a saved trial. */
    if (!committed && OTAManager_Verified())
    {
        sg_commit_tick = xTaskGetTickCount();
#if DEBUG_LOG_ENABLE
        log_i("CM%u trial saved. Waiting for SEND_OK before reset.",
              (OTA_CORE_CM4 == OTAManager_Core()) ? 4U : 7U);
#endif  /* DEBUG_LOG_ENABLE */
    }
#if DEBUG_LOG_ENABLE
    else if ((OTA_STATUS_OK == p_payload[0]) &&
             (OTA_CMD_BEGIN_SESSION == p_frame->command))
    {
        log_i("CM%u OTA session started.",
              (OTA_CORE_CM4 == OTAManager_Core()) ? 4U : 7U);
    }
#endif  /* DEBUG_LOG_ENABLE */
    sg_reply.reboot_reply = (OTA_STATUS_OK == p_payload[0]) &&
                            ((OTA_CMD_VERIFY == p_frame->command) ||
                             (OTA_CMD_RESET == p_frame->command));

    const ota_frame_t response =
    {
        .p_payload     =                            p_payload,
        .payload_bytes =                               length,
        .sequence      =                    p_frame->sequence,
        .command       = p_frame->command | OTA_RESPONSE_MASK,
    };
    size_t written = 0U;
    const ota_protocol_status_t result = OTAProtocol_BuildFrame(
        &response, sg_reply.data, sizeof(sg_reply.data), &written);
    if (OTA_PROTOCOL_OK != result)
    {
#if DEBUG_LOG_ENABLE
        log_e("SOIP reply encoding failed: %d", (int)result);
#endif  /* DEBUG_LOG_ENABLE */
        return;
    }

    sg_reply.length = (uint16_t)written;
    while (!atomic_load(&sg_reset))
    {
        if (pdPASS == xQueueSend(sg_p_tx, &sg_reply,
                                 pdMS_TO_TICKS(OTA_ACTIVE_WAIT_MS)))
        {
            return;
        }
        OTA_Poll();
    }
}

/**
 * @brief Append one TCP block and dispatch every complete frame in order.
 * @param[in] p_block : Copied RX item with a valid length.
 * @note At most OTA_MAX_FRAME_BYTES - 1 bytes can remain incomplete.
 */
static void OTA_ProcessBlock(const ota_block_t * const p_block)
{
    /************** 1. Append the next block **************/
    if ((NULL == p_block) || (0U == p_block->length) ||
        (p_block->length > OTA_BLOCK_BYTES) ||
        (sg_used >= OTA_MAX_FRAME_BYTES))
    {
        sg_used = 0U;
        return;
    }
    (void)memcpy(&sg_stream[sg_used], p_block->data, p_block->length);
    sg_used += p_block->length;

    /************ 2. Dispatch before compaction ***********/
    size_t offset = 0U;
    while ((offset < sg_used) && !atomic_load(&sg_reset))
    {
        ota_frame_t frame    = {0};
        size_t      consumed =  0U;
        const ota_protocol_status_t result = OTAProtocol_TryParse(
            &sg_stream[offset], sg_used - offset, &frame, &consumed);
        if (OTA_PROTOCOL_NEED_MORE == result)
        {
            offset += consumed;
            break;
        }
        if (OTA_PROTOCOL_OK != result)
        {
            sg_used = 0U;
            return;
        }
        OTA_Reply(&frame);
        offset += consumed;
    }

    /************* 3. Retain only the suffix **************/
    sg_used -= offset;
    if ((0U != offset) && (0U != sg_used))
    {
        (void)memmove(sg_stream, &sg_stream[offset], sg_used);
    }
}

/**
 * @brief Wait for input and clear old session data before resuming traffic.
 * @param[in] p_argument : Unused. Pass NULL.
 * @return None. The task runs until reset.
 */
void OTA_TaskEntry(void * const p_argument)
{
    (void)p_argument;

    /*************** 1. Report task startup ***************/
#if DEBUG_LOG_ENABLE
    log_i("CM7/CM4 OTA task started. Idle wait=%lu ms.",
          (unsigned long)OTA_IDLE_WAIT_MS);

    /* Sample after the first log call has used the task stack. */
    const size_t      free_bytes =            xPortGetFreeHeapSize();
    const UBaseType_t free_words = uxTaskGetStackHighWaterMark(NULL);
    log_i("Free heap=%lu bytes, OTA stack low-water mark=%lu words.",
          (unsigned long)free_bytes, (unsigned long)free_words);
#endif  /* DEBUG_LOG_ENABLE */

    /************ 2. Receive or reset the stream **********/
    ota_block_t block = {0};
    for (;;)
    {
        OTA_Poll();
        if (atomic_load(&sg_reset))
        {
            /* Keep the old token and queued replies off a new connection. */
            if (OTAManager_Verified())
            {
                vTaskDelay(pdMS_TO_TICKS(OTA_ACTIVE_WAIT_MS));
                continue;
            }
            /* Release from the OTA owner task before accepting a new peer. */
            if (!OTAManager_Reset())
            {
#if DEBUG_LOG_ENABLE
                log_e("CM4 release failed after disconnect.");
#endif  /* DEBUG_LOG_ENABLE */
            }
            sg_used = 0U;
            if ((pdPASS != xQueueReset(sg_p_rx)) ||
                (pdPASS != xQueueReset(sg_p_tx)))
            {
                vTaskDelay(pdMS_TO_TICKS(OTA_IDLE_WAIT_MS));
                continue;
            }
            atomic_store(&sg_reset, false);
        }

        const TickType_t wait = OTAManager_Verified() ?
                                pdMS_TO_TICKS(OTA_ACTIVE_WAIT_MS) :
                                pdMS_TO_TICKS(OTA_IDLE_WAIT_MS);
        if ((pdPASS == xQueueReceive(sg_p_rx, &block, wait)) &&
            !atomic_load(&sg_reset))
        {
            OTA_ProcessBlock(&block);
        }
    }
}

/**************************** Function Definitions ****************************/
