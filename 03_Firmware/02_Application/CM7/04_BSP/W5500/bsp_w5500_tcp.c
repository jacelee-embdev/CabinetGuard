/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_w5500_tcp.c
 *
 * @par dependencies
 * - bsp_w5500_tcp.h, stddef.h, FreeRTOS.h, task.h, socket.h
 * - network_config.h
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

/********************************** Includes **********************************/

#include "bsp_w5500_tcp.h"        /* Module header                            */

#include <stddef.h>               /* C standard library                       */

#include "FreeRTOS.h"             /* Middleware                               */
#include "task.h"
#include "socket.h"

#include "network_config.h"       /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

_Static_assert(NETWORK_TCP_SOCKET < _WIZCHIP_SOCK_NUM_, "Invalid socket");
_Static_assert((NETWORK_TCP_PORT > 0U) && (NETWORK_TCP_PORT <= UINT16_MAX),
               "Invalid TCP port");

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static TickType_t sg_connect_tick = 0U;
static TickType_t sg_send_tick    = 0U;
static uint8_t    sg_sending      = 0U;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Prefer the first SPI failure to subsequent ioLibrary errors.
 * @param[in] code : Raw ioLibrary error or unexpected response.
 * @return Negative BSP status.
 */
static w5500_status_t W5500TCP_Error(const int32_t code)
{
    const w5500_status_t status = W5500_IOStatus();
    if (BSP_W5500_OK != status)
    {
        return status;
    }
    if ((SOCKERR_TIMEOUT == code) || (SOCKERR_CHIPTIMEOUT == code))
    {
        return BSP_W5500_TIMEOUT;
    }
    if ((SOCKERR_SOCKCLOSED == code) || (SOCKERR_SOCKSTATUS == code))
    {
        return BSP_W5500_CLOSED;
    }
    return BSP_W5500_SOCKET;
}

/**
 * @brief Abort the socket, including pending sends and connections.
 * @return BSP_W5500_OK or a negative BSP error.
 */
w5500_status_t W5500TCP_Close(void)
{
    const w5500_status_t status = W5500_BeginIO();
    if (BSP_W5500_OK != status)
    {
        return status;
    }
    sg_sending = 0U;
    const int8_t result = close(NETWORK_TCP_SOCKET);
    return (SOCK_OK == result) ? W5500_IOStatus() : W5500TCP_Error(result);
}

/**
 * @brief Start a nonblocking connection without replacing a live socket.
 * @return BSP_W5500_PENDING, BSP_W5500_OK or a negative BSP error.
 */
w5500_status_t W5500TCP_Connect(void)
{
    uint8_t link = 0U;
    const w5500_status_t status = W5500_ReadLink(&link);
    if (BSP_W5500_OK != status)
    {
        return status;
    }
    if (0U == link)
    {
        return BSP_W5500_LINK_DOWN;
    }
    const uint8_t sn = NETWORK_TCP_SOCKET;
    if ((SOCK_CLOSED != getSn_SR(sn)) || (BSP_W5500_OK != W5500_IOStatus()))
    {
        return W5500TCP_Error(SOCK_BUSY);
    }

    /************ 1. Allocate an ephemeral port *************/
    sg_sending = 0U;
    int8_t result = socket(sn, Sn_MR_TCP, 0U, SF_IO_NONBLOCK);
    if ((sn == result) && (BSP_W5500_OK == W5500_IOStatus()))
    {
        /******** 2. Start handshake ********/
        uint8_t peer[4U] = NETWORK_HOST;
        sg_connect_tick = xTaskGetTickCount();
        result = connect(sn, peer, NETWORK_TCP_PORT);
        if (BSP_W5500_OK == W5500_IOStatus())
        {
            if (SOCK_BUSY == result)
            {
                return BSP_W5500_PENDING;
            }
            if (SOCK_OK == result)
            {
                return BSP_W5500_OK;
            }
        }
    }

    const w5500_status_t error   = W5500TCP_Error(result);
    const w5500_status_t cleanup = W5500TCP_Close();
    return (BSP_W5500_OK == cleanup) ? error : cleanup;
}

/**
 * @brief Sample socket progress and bound the handshake and SEND_OK wait.
 * @return BSP_W5500_OK, BSP_W5500_PENDING or a negative BSP status.
 */
w5500_status_t W5500TCP_Poll(void)
{
    uint8_t link = 0U;
    const w5500_status_t status = W5500_ReadLink(&link);
    if (BSP_W5500_OK != status)
    {
        return status;
    }
    if (0U == link)
    {
        return BSP_W5500_LINK_DOWN;
    }

    const uint8_t    sn    = NETWORK_TCP_SOCKET;
    const uint8_t    state =       getSn_SR(sn);
    const uint8_t    flags =       getSn_IR(sn);
    const TickType_t now   = xTaskGetTickCount();
    if (BSP_W5500_OK != W5500_IOStatus())
    {
        return W5500_IOStatus();
    }
    if (0U != (flags & Sn_IR_TIMEOUT))
    {
        return BSP_W5500_TIMEOUT;
    }

    switch (state)
    {
        case SOCK_INIT:
        case SOCK_SYNSENT:
        case SOCK_SYNRECV:
            if ((now - sg_connect_tick) >= pdMS_TO_TICKS(NETWORK_CONNECT_MS))
            {
                return BSP_W5500_TIMEOUT;
            }
            return BSP_W5500_PENDING;

        case SOCK_ESTABLISHED:
        case SOCK_CLOSE_WAIT:
            /* Leave SEND_OK for the next ioLibrary send to consume. */
            if (0U != (flags & Sn_IR_SENDOK))
            {
                sg_sending = 0U;
            }
            if ((0U != sg_sending) &&
                ((now - sg_send_tick) >= pdMS_TO_TICKS(NETWORK_SEND_MS)))
            {
                return BSP_W5500_TIMEOUT;
            }
            return BSP_W5500_OK;

        case SOCK_CLOSED:
            return BSP_W5500_CLOSED;

        default:
            return BSP_W5500_SOCKET;
    }
}

/**
 * @brief Inspect the most recent successful socket poll without extra SPI.
 * @return True when no submitted TCP send is waiting for SEND_OK.
 * @note Only use after a positive send and a successful poll on that socket.
 */
bool W5500TCP_SendComplete(void)
{
    return 0U == sg_sending;
}

/**
 * @brief Submit one chunk, leaving unsent bytes with the caller.
 * @param[in] p_data : Readable data for ioLibrary.
 * @param[in] length : Nonzero byte count.
 * @return Accepted count, zero when busy or a negative BSP error.
 */
int32_t W5500TCP_Send(uint8_t * const p_data, const uint16_t length)
{
    if ((NULL == p_data) || (0U == length))
    {
        return BSP_W5500_ARGUMENT;
    }
    const w5500_status_t status = W5500TCP_Poll();
    if (BSP_W5500_OK != status)
    {
        return (BSP_W5500_PENDING == status) ? 0 : status;
    }
    if (0U != sg_sending)
    {
        return 0;
    }

    const int32_t count = send(NETWORK_TCP_SOCKET, p_data, length);
    if ((count < 0) || (BSP_W5500_OK != W5500_IOStatus()))
    {
        return W5500TCP_Error(count);
    }
    if (count > 0)
    {
        sg_send_tick = xTaskGetTickCount();
        sg_sending   =                   1U;
    }
    return count;
}

/**
 * @brief Consume available bytes, including final data after a peer FIN.
 * @param[out] p_data   : Destination buffer.
 * @param[in]  capacity : Number of writable bytes.
 * @return Received count, zero when busy or a negative BSP error.
 */
int32_t W5500TCP_Receive(uint8_t * const p_data, const uint16_t capacity)
{
    if ((NULL == p_data) || (0U == capacity))
    {
        return BSP_W5500_ARGUMENT;
    }
    const w5500_status_t status = W5500TCP_Poll();
    if (BSP_W5500_OK != status)
    {
        return (BSP_W5500_PENDING == status) ? 0 : status;
    }
    const int32_t count = recv(NETWORK_TCP_SOCKET, p_data, capacity);
    if ((count < 0) || (BSP_W5500_OK != W5500_IOStatus()))
    {
        return W5500TCP_Error(count);
    }
    return count;
}

/**************************** Function Definitions ****************************/
