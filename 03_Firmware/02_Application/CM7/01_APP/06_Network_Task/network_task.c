/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file network_task.c
 *
 * @par dependencies
 * - network_task.h, stddef.h, stdint.h, string.h
 * - FreeRTOS.h, task.h, queue.h, debug.h, elog.h
 * - network_config.h, ota_task.h, bsp_w5500.h, bsp_w5500_tcp.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Own the W5500 and exchange TCP data with the CM7 OTA task.
 *
 * Processing flow:
 *
 * Configure static IPv4, wait for link and connect to the PC. Retry socket
 * errors without resetting the PHY. Recover chip faults by reinitializing.
 * Service at most one diagnostic command, one RX block and one TX block
 * per iteration. Keep unsent bytes until accepted or disconnected.
 *
 * @version v0.8.8 2026-12-31
 *
 * @note 1 tab == 4 spaces! TCP payloads never enter the RTT command parser.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "network_task.h"         /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"
#if TEST_TASK_ENABLE
#include "queue.h"
#endif  /* TEST_TASK_ENABLE */

#include "debug.h"                /* Middleware                               */
#if DEBUG_LOG_ENABLE
#define LOG_TAG "NET"
#include "elog.h"
#define NET_LOG(...) log_i(__VA_ARGS__)
#else
#define NET_LOG(...) ((void)0)
#endif  /* DEBUG_LOG_ENABLE */

#include "network_config.h"       /* User modules                             */
#include "ota_task.h"
#include "bsp_w5500.h"
#include "bsp_w5500_tcp.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define NETWORK_QUEUE_DEPTH (8U)   /* Bounded RTT request backlog.            */
#define NETWORK_ID_READS   (10U)   /* Consecutive VERSIONR checks.            */

_Static_assert(pdMS_TO_TICKS(NETWORK_POLL_MS) > 0U, "Invalid task delay");
_Static_assert((NETWORK_BUFFER_BYTES > 0U) &&
               (NETWORK_BUFFER_BYTES <= OTA_BLOCK_BYTES), "Invalid RX size");

typedef struct network_stream
{
    ota_block_t       tx;  /* Reply retained across partial sends.            */
    uint16_t      offset;  /* Bytes accepted by the socket.                   */
    TickType_t  progress;  /* Last TX progress or start of send attempt.      */
    uint32_t    received;  /* Session bytes received.                         */
    uint32_t      queued;  /* Session bytes submitted.                        */
} network_stream_t;  /* TCP session state */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static network_stream_t sg_stream =          {0};
static network_state_t  sg_state  = NETWORK_INIT;
static TickType_t       sg_start  =           0U;
static TickType_t       sg_delay  =           0U;
static uint8_t          sg_link   =           0U;
static uint8_t          sg_auto   =           1U;

#if TEST_TASK_ENABLE
static StaticQueue_t     sg_queue;
static network_command_t sg_storage[NETWORK_QUEUE_DEPTH];
static QueueHandle_t     sg_p_queue = NULL;
#endif  /* TEST_TASK_ENABLE */

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Schedule the next network operation without blocking commands.
 * @param[in] state    : Next state.
 * @param[in] delay_ms : Minimum delay before servicing the state.
 */
static void Network_Schedule(const network_state_t state,
                             const uint32_t delay_ms)
{
    sg_state = state;
    sg_start = xTaskGetTickCount();
    sg_delay = pdMS_TO_TICKS(delay_ms);
}

/**
 * @brief Report the socket state and the last or current session counts.
 */
static void Network_Status(void)
{
#if DEBUG_LOG_ENABLE
    static const char * const names[] =
    {
        [NETWORK_INIT]        = "INIT",
        [NETWORK_WAIT_LINK]   = "WAIT_LINK",
        [NETWORK_CONNECTING]  = "CONNECTING",
        [NETWORK_ESTABLISHED] = "ESTABLISHED",
        [NETWORK_RETRY]       = "RETRY",
        [NETWORK_PAUSED]      = "CLOSED",
    };
    const uint8_t host[4U] = NETWORK_HOST;
    NET_LOG("TCP %s socket=%u peer=%u.%u.%u.%u:%u RX=%lu queued=%lu auto=%u",
            names[sg_state], NETWORK_TCP_SOCKET, host[0], host[1], host[2],
            host[3], NETWORK_TCP_PORT, (unsigned long)sg_stream.received,
            (unsigned long)sg_stream.queued, sg_auto);
#endif  /* DEBUG_LOG_ENABLE */
}

/**
 * @brief Drop pending data and recover only the affected layer.
 * @param[in] reason : Failure code, or BSP_W5500_OK for a manual close.
 */
static void Network_Stop(const w5500_status_t reason)
{
    OTA_NotifyDisconnect();
    const w5500_status_t result = W5500TCP_Close();
    sg_stream.tx.length       =    0U;
    sg_stream.tx.reboot_reply = false;
    sg_stream.offset          =    0U;
    if (BSP_W5500_OK != reason)
    {
        NET_LOG("TCP session ended: status=%d", (int)reason);
    }
    if ((BSP_W5500_OK != result) || (BSP_W5500_IO == reason) ||
        (BSP_W5500_NOT_READY == reason) || (BSP_W5500_VERSION == reason))
    {
        NET_LOG("W5500 recovery: close=%d", (int)result);
        Network_Schedule(NETWORK_INIT, NETWORK_RETRY_MS);
    }
    else if (0U == sg_auto)
    {
        Network_Schedule(NETWORK_PAUSED, NETWORK_LINK_MS);
    }
    else if (BSP_W5500_LINK_DOWN == reason)
    {
        sg_link = 0U;
        NET_LOG("NET PHY=DOWN");
        Network_Schedule(NETWORK_WAIT_LINK, NETWORK_LINK_MS);
    }
    else
    {
        Network_Schedule(NETWORK_RETRY, NETWORK_RETRY_MS);
    }
}

/**
 * @brief Configure the chip even with the Ethernet cable disconnected.
 */
static void Network_Setup(void)
{
    uint8_t version = 0U;
    w5500_status_t status = W5500_Init(&version);
    if (BSP_W5500_OK == status)
    {
        status = W5500_ConfigureNetwork();
    }
    if (BSP_W5500_OK != status)
    {
        NET_LOG("W5500 init FAIL: status=%d VERSIONR=0x%02X",
                (int)status, version);
        Network_Schedule(NETWORK_INIT, NETWORK_RETRY_MS);
        return;
    }

    sg_link = 0U;
    NET_LOG("W5500 ready VERSIONR=0x%02X. Waiting for link.", version);
    Network_Schedule(sg_auto ? NETWORK_WAIT_LINK : NETWORK_PAUSED, 0U);
}

/**
 * @brief Poll an idle PHY and start a session only when permitted.
 */
static void Network_CheckLink(void)
{
    static const uint8_t ip[4U]  = NETWORK_IP;
    static const uint8_t mac[6U] = NETWORK_MAC;
    w5500_network_t info = {0};
    uint8_t version = 0U;
    w5500_status_t status = W5500_ReadVersion(&version);
    if (BSP_W5500_OK == status)
    {
        status = W5500_ReadNetwork(&info);
    }
    /* A reset of the module alone preserves VERSIONR but clears IPv4. */
    if ((BSP_W5500_OK == status) &&
        ((0 != memcmp(info.ip, ip, sizeof(ip))) ||
         (0 != memcmp(info.mac, mac, sizeof(mac)))))
    {
        status = BSP_W5500_CONFIG;
    }
    if (BSP_W5500_OK != status)
    {
        NET_LOG("W5500 probe FAIL: status=%d", (int)status);
        Network_Schedule(NETWORK_INIT, NETWORK_RETRY_MS);
        return;
    }
    const uint8_t link = info.link_up;
    if (sg_link != link)
    {
        sg_link = link;
        NET_LOG("NET PHY=%s", link ? "UP" : "DOWN");
    }
    /* After disconnect, wait for OTA to drain the queues or reboot. */
    if ((0U == sg_auto) || (0U == link) || !OTA_CanReceive())
    {
        Network_Schedule(sg_auto ? NETWORK_WAIT_LINK : NETWORK_PAUSED,
                         NETWORK_LINK_MS);
        return;
    }

    status = W5500TCP_Connect();
    if ((BSP_W5500_PENDING != status) && (BSP_W5500_OK != status))
    {
        Network_Stop(status);
        return;
    }
    sg_stream = (network_stream_t){0};
    Network_Schedule(NETWORK_CONNECTING, 0U);
    Network_Status();
}

/**
 * @brief Read only when the sole RX producer has room to post the bytes.
 * @return BSP_W5500_OK on progress or idle, a negative status on failure.
 */
static w5500_status_t Network_Receive(void)
{
    if (!OTA_CanReceive())
    {
        return BSP_W5500_OK;
    }

    ota_block_t block = {0};
    const int32_t count = W5500TCP_Receive(block.data, NETWORK_BUFFER_BYTES);
    if (count <= 0)
    {
        return (w5500_status_t)count;
    }
    block.length = (uint16_t)count;
    if (0 != OTA_PostRx(&block))
    {
        /* Fail closed if a consumed TCP block cannot reach the parser. */
        return BSP_W5500_MEMORY;
    }
    sg_stream.received += (uint32_t)count;
    return BSP_W5500_OK;
}

/**
 * @brief Drain replies even when the RX queue is full.
 * @return BSP_W5500_OK on progress or idle, a negative status on failure.
 */
static w5500_status_t Network_Send(void)
{
    if (sg_stream.offset == sg_stream.tx.length)
    {
        /* Retain a reset reply until its last SEND_OK has been observed. */
        if (sg_stream.tx.reboot_reply || !OTA_TakeTx(&sg_stream.tx))
        {
            return BSP_W5500_OK;
        }
        sg_stream.offset   =                  0U;
        sg_stream.progress = xTaskGetTickCount();
    }

    const int32_t sent = W5500TCP_Send(&sg_stream.tx.data[sg_stream.offset],
                                       sg_stream.tx.length - sg_stream.offset);
    if (sent < 0)
    {
        return (w5500_status_t)sent;
    }
    const TickType_t now = xTaskGetTickCount();
    if (sent > 0)
    {
        sg_stream.offset  += (uint16_t)sent;
        sg_stream.queued  += (uint32_t)sent;
        sg_stream.progress =            now;
    }
    else if ((now - sg_stream.progress) >= pdMS_TO_TICKS(NETWORK_SEND_MS))
    {
        return BSP_W5500_TIMEOUT;
    }
    return BSP_W5500_OK;
}

/**
 * @brief Advance the handshake and service both directions without blocking.
 */
static void Network_Service(void)
{
    w5500_status_t result = W5500TCP_Poll();
    if (BSP_W5500_PENDING == result)
    {
        return;
    }
    if (BSP_W5500_OK == result)
    {
        if (NETWORK_CONNECTING == sg_state)
        {
            Network_Schedule(NETWORK_ESTABLISHED, 0U);
            Network_Status();
        }
        /* Poll sampled SEND_OK. A queued or partial reply is not complete. */
        if (sg_stream.tx.reboot_reply &&
            (sg_stream.offset == sg_stream.tx.length) &&
            W5500TCP_SendComplete())
        {
            sg_stream.tx.reboot_reply = false;
            OTA_NotifyReplySent();
        }
        result = Network_Receive();
        if (BSP_W5500_OK == result)
        {
            result = Network_Send();
        }
    }
    if (BSP_W5500_OK != result)
    {
        Network_Stop(result);
    }
}

#if TEST_TASK_ENABLE
/**
 * @brief Allocate the command queue once before starting the scheduler.
 * @return One when the queue is ready, zero otherwise.
 */
int Network_InitQueue(void)
{
    if (NULL == sg_p_queue)
    {
        sg_p_queue = xQueueCreateStatic(NETWORK_QUEUE_DEPTH,
                                        sizeof(network_command_t),
                                        (uint8_t *)sg_storage, &sg_queue);
    }
    return NULL != sg_p_queue;
}

/**
 * @brief Post a value without accessing the W5500 or waiting for space.
 * @param[in] command : Command from the local RTT parser.
 * @return One if accepted, zero on invalid input or queue failure.
 */
int Network_Post(const network_command_t command)
{
    if ((NULL == sg_p_queue) ||
        ((unsigned int)command > (unsigned int)NETWORK_CMD_CLOSE))
    {
        return 0;
    }
    return pdPASS == xQueueSend(sg_p_queue, &command, 0U);
}

/**
 * @brief Repeat the SPI version check without resetting a live socket.
 */
static void Network_Probe(void)
{
    uint8_t version = 0U;
    for (unsigned int i = 0U; i < NETWORK_ID_READS; i++)
    {
        const w5500_status_t result = W5500_ReadVersion(&version);
        if (BSP_W5500_OK != result)
        {
            NET_LOG("W5500 read %u FAIL: status=%d VERSIONR=0x%02X",
                    i + 1U, (int)result, version);
            return;
        }
    }
    NET_LOG("W5500 PASS: VERSIONR=0x%02X reads=%u", version, NETWORK_ID_READS);
}

/**
 * @brief Display current register values without changing the session.
 */
static void Network_Info(void)
{
    w5500_network_t info = {0};
    const w5500_status_t result = W5500_ReadNetwork(&info);
    if (BSP_W5500_OK != result)
    {
        NET_LOG("NET FAIL: status=%d", (int)result);
        return;
    }
    NET_LOG("NET IP=%u.%u.%u.%u mask=%u.%u.%u.%u GW=%u.%u.%u.%u",
            info.ip[0], info.ip[1], info.ip[2], info.ip[3],
            info.mask[0], info.mask[1], info.mask[2], info.mask[3],
            info.gateway[0], info.gateway[1], info.gateway[2], info.gateway[3]);
    NET_LOG("NET MAC=%02X:%02X:%02X:%02X:%02X:%02X PHY=%s",
            info.mac[0], info.mac[1], info.mac[2], info.mac[3],
            info.mac[4], info.mac[5], info.link_up ? "UP" : "DOWN");
}

/**
 * @brief Process one request per poll so RTT cannot starve TCP.
 */
static void Network_Command(void)
{
    network_command_t command;
    if (pdPASS != xQueueReceive(sg_p_queue, &command, 0U))
    {
        return;
    }
    switch (command)
    {
        case NETWORK_CMD_PROBE:
            Network_Probe();
            break;

        case NETWORK_CMD_INFO:
            Network_Info();
            break;

        case NETWORK_CMD_STATUS:
            Network_Status();
            break;

        case NETWORK_CMD_OPEN:
            sg_auto = 1U;
            if ((NETWORK_PAUSED == sg_state) || (NETWORK_RETRY == sg_state))
            {
                Network_Schedule(NETWORK_WAIT_LINK, 0U);
            }
            Network_Status();
            break;

        case NETWORK_CMD_CLOSE:
            sg_auto = 0U;
            if ((NETWORK_CONNECTING == sg_state) ||
                (NETWORK_ESTABLISHED == sg_state))
            {
                Network_Stop(BSP_W5500_OK);
            }
            else if (NETWORK_INIT != sg_state)
            {
                Network_Schedule(NETWORK_PAUSED, 0U);
            }
            Network_Status();
            break;

        default:
            break;
    }
}
#endif  /* TEST_TASK_ENABLE */

/**
 * @brief Advance at most one network state per tick of the worker.
 */
static void Network_Poll(void)
{
#if TEST_TASK_ENABLE
    Network_Command();
#endif  /* TEST_TASK_ENABLE */
    if ((xTaskGetTickCount() - sg_start) < sg_delay)
    {
        return;
    }
    switch (sg_state)
    {
        case NETWORK_INIT:
            Network_Setup();
            break;

        case NETWORK_WAIT_LINK:
        case NETWORK_PAUSED:
        case NETWORK_RETRY:
            Network_CheckLink();
            break;

        case NETWORK_CONNECTING:
        case NETWORK_ESTABLISHED:
            Network_Service();
            break;

        default:
            Network_Schedule(NETWORK_INIT, NETWORK_RETRY_MS);
            break;
    }
}

/**
 * @brief Own all W5500 calls independently of the optional RTT task.
 * @param[in] p_argument : Unused. Pass NULL.
 * @return None. The task runs until reset.
 */
void Network_TaskEntry(void * const p_argument)
{
    (void)p_argument;

    for (;;)
    {
        Network_Poll();
        vTaskDelay(pdMS_TO_TICKS(NETWORK_POLL_MS));
    }
}

/**************************** Function Definitions ****************************/
