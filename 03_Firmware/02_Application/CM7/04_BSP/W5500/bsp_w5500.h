/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_w5500.h
 *
 * @par dependencies
 * - stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief W5500 initialization, static IPv4 configuration and link status.
 *
 * Processing flow:
 *
 * Call W5500_Init after MX_GPIO_Init and MX_SPI1_Init. Check the result
 * before reading VERSIONR again. Initialization resets all sockets.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Use one CM7 task with the scheduler running.
 *
 ******************************************************************************/

#ifndef __BSP_W5500_H__
#define __BSP_W5500_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef enum w5500_status
{
    BSP_W5500_OK          =   0,  /* Operation completed.                     */
    BSP_W5500_ARGUMENT    =  -1,  /* Invalid parameter.                       */
    BSP_W5500_NOT_READY   =  -2,  /* SPI or chip not initialized.             */
    BSP_W5500_CONTEXT     =  -3,  /* Invalid execution context.               */
    BSP_W5500_TIMEOUT     =  -4,  /* HAL transfer timed out.                  */
    BSP_W5500_IO          =  -5,  /* SPI transfer failed.                     */
    BSP_W5500_VERSION     =  -6,  /* Unexpected VERSIONR value.               */
    BSP_W5500_MEMORY      =  -7,  /* Socket memory setup failed.              */
    BSP_W5500_CONFIG      =  -8,  /* Network settings failed readback.        */
    BSP_W5500_LINK_DOWN   =  -9,  /* No Ethernet link.                        */
    BSP_W5500_SOCKET      = -10,  /* Socket command or state error.           */
    BSP_W5500_CLOSED      = -11,  /* Connection closed by peer.               */
    BSP_W5500_PENDING     =   1,  /* Nonblocking handshake in progress.       */
} w5500_status_t;  /* W5500 operation result */

typedef struct w5500_network
{
    uint8_t     mac[6U];  /* Station address.                                 */
    uint8_t      ip[4U];  /* Board IPv4 address.                              */
    uint8_t    mask[4U];  /* Subnet mask.                                     */
    uint8_t gateway[4U];  /* Default gateway.                                 */
    uint8_t     link_up;  /* One when the PHY detects a link.                 */
} w5500_network_t;  /* Network register snapshot */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Reset the W5500, check its ID and configure socket memory.
 *
 * @param[out] p_version : Required. Receives the ID even on an ID mismatch.
 *
 * @return BSP_W5500_OK on success or a negative w5500_status_t on failure.
 *
 * @note Resets existing connections. No IP or link is required.
 */
w5500_status_t W5500_Init(uint8_t *p_version);

/**
 * @brief Read the version register again without resetting the chip.
 *
 * @param[out] p_version : Required. Receives the ID even on an ID mismatch.
 *
 * @return BSP_W5500_OK for 0x04, BSP_W5500_VERSION for another ID,
 *         or a negative argument, context, readiness or transfer error.
 */
w5500_status_t W5500_ReadVersion(uint8_t *p_version);

/**
 * @brief Apply static addressing and enable hardware ping replies.
 * @return BSP_W5500_OK after readback, including when the cable is absent.
 * @note Call after W5500_Init and before opening any socket.
 */
w5500_status_t W5500_ConfigureNetwork(void);

/**
 * @brief Read the current chip registers without changing socket state.
 * @param[out] p_info : Required snapshot, updated only on success.
 * @return BSP_W5500_OK or a negative argument, readiness or SPI error.
 */
w5500_status_t W5500_ReadNetwork(w5500_network_t *p_info);

/**
 * @brief Read PHY link state without waiting for negotiation.
 * @param[out] p_up : Required output, one for up and zero for down.
 * @return BSP_W5500_OK or a negative argument, readiness or SPI error.
 */
w5500_status_t W5500_ReadLink(uint8_t *p_up);

/**
 * @brief Check task context and clear the previous SPI callback result.
 * @return BSP_W5500_OK only after initialization in a runnable task.
 * @note For the BSP and its socket adapter only. Does not select the chip.
 */
w5500_status_t W5500_BeginIO(void);

/**
 * @brief Get the SPI callback result for the current BSP operation.
 * @return First transfer error since the last successful bus check.
 * @note Used by the TCP adapter in the same task as W5500_ReadLink.
 */
w5500_status_t W5500_IOStatus(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BSP_W5500_H__ */
