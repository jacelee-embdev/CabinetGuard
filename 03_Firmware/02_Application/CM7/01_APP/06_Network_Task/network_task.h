/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file network_task.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief CM7 network task and optional asynchronous diagnostics.
 *
 * Processing flow:
 *
 * Use one worker for TCP and local diagnostics. Pass SOIP bytes through
 * the OTA queues and retain unsent replies until sent or disconnected.
 *
 * @version v0.8.8 2026-12-31
 *
 * @note 1 tab == 4 spaces! The worker starts connecting automatically.
 *
 ******************************************************************************/

#ifndef __NETWORK_TASK_H__
#define __NETWORK_TASK_H__

/********************************** Defines ***********************************/

typedef enum network_state
{
    NETWORK_INIT = 0,     /* Hardware initialization or recovery.             */
    NETWORK_WAIT_LINK,    /* Configured, waiting for a physical link.         */
    NETWORK_CONNECTING,   /* TCP handshake in progress.                       */
    NETWORK_ESTABLISHED,  /* Stream ready for binary transfers.               */
    NETWORK_RETRY,        /* Socket closed, reconnect delay in progress.      */
    NETWORK_PAUSED,       /* Local close suspended automatic connections.     */
} network_state_t;

#if TEST_TASK_ENABLE
typedef enum network_command
{
    NETWORK_CMD_PROBE = 0,  /* Check VERSIONR without resetting the chip.     */
    NETWORK_CMD_INFO,       /* Report actual IP, MAC and PHY registers.       */
    NETWORK_CMD_STATUS,     /* Report session state and byte counters.        */
    NETWORK_CMD_OPEN,       /* Resume automatic connections.                  */
    NETWORK_CMD_CLOSE,      /* Pause connections until open or reset.         */
} network_command_t;
#endif  /* TEST_TASK_ENABLE */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Run the only CM7 task allowed to access the W5500.
 * @param[in] p_argument : Unused. Pass NULL.
 * @return None. The task runs until reset.
 */
void Network_TaskEntry(void *p_argument);

#if TEST_TASK_ENABLE
/**
 * @brief Create the command queue in OS_Init before starting either task.
 * @return One if the queue is ready, zero on failure.
 */
int Network_InitQueue(void);

/**
 * @brief Enqueue one diagnostic request from task context without waiting.
 * @param[in] command : Request handled by the network task.
 * @return One if queued, zero if invalid, unavailable or full.
 * @note Results are reported asynchronously through the network log.
 */
int Network_Post(network_command_t command);
#endif  /* TEST_TASK_ENABLE */

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __NETWORK_TASK_H__ */
