/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_w5500_tcp.h
 *
 * @par dependencies
 * - stdbool.h, stdint.h, bsp_w5500.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Nonblocking W5500 TCP client for the configured PC endpoint.
 *
 * Processing flow:
 *
 * Configure IPv4 before connecting. Poll the socket from one owner task.
 * Retry only unsent bytes. Close before starting another connection.
 *
 * @version v0.8.8 2026-12-31
 *
 * @note 1 tab == 4 spaces! No other task may access W5500 registers.
 *
 ******************************************************************************/


#ifndef __BSP_W5500_TCP_H__
#define __BSP_W5500_TCP_H__

/********************************** Includes **********************************/

#include <stdbool.h>              /* C standard library                       */
#include <stdint.h>

#include "bsp_w5500.h"            /* User modules                             */

/********************************** Includes **********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Open the configured client socket and start a TCP handshake.
 * @return BSP_W5500_PENDING, BSP_W5500_OK or a negative error.
 * @note The host must listen on NETWORK_TCP_PORT. No automatic retries.
 */
w5500_status_t W5500TCP_Connect(void);

/**
 * @brief Check the PHY, handshake and pending send without blocking.
 * @return BSP_W5500_OK for a usable stream, BSP_W5500_PENDING during
 *         connection, BSP_W5500_CLOSED after EOF, or a negative error.
 * @note Poll regularly even when idle. Close on EOF or error.
 */
w5500_status_t W5500TCP_Poll(void);

/**
 * @brief Inspect the most recent successful socket poll without extra SPI.
 * @return True when no submitted TCP send is waiting for SEND_OK.
 * @note Only use after a positive send and a successful poll on that socket.
 */
bool W5500TCP_SendComplete(void);

/**
 * @brief Queue bytes for transmission on the current connection.
 * @param[in] p_data : Readable buffer. ioLibrary expects a mutable pointer.
 * @param[in] length : Number of bytes requested, greater than zero.
 * @return Bytes accepted, zero for busy or a negative BSP error.
 * @note Advance by the returned count. A positive count is not a peer ACK.
 */
int32_t W5500TCP_Send(uint8_t *p_data, uint16_t length);

/**
 * @brief Read a portion of the stream without waiting for new data.
 * @param[out] p_data   : Writable receive buffer.
 * @param[in]  capacity : Available bytes, greater than zero.
 * @return Bytes copied, zero for busy or a negative BSP error.
 */
int32_t W5500TCP_Receive(uint8_t *p_data, uint16_t capacity);

/**
 * @brief Abort this socket and discard any remaining data.
 * @return BSP_W5500_OK or a negative BSP error.
 */
w5500_status_t W5500TCP_Close(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BSP_W5500_TCP_H__ */
