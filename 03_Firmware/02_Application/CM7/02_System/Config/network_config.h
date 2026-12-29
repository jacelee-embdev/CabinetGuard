/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file network_config.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Static IPv4 settings for one CM7 board and its TCP peer.
 *
 * Processing flow:
 *
 * Reserve the board address and a unique locally administered MAC on the LAN.
 * Set the PC address and listening port before building the CM7 image.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Use network byte order for all address lists.
 *
 ******************************************************************************/

#ifndef __NETWORK_CONFIG_H__
#define __NETWORK_CONFIG_H__

/********************************** Defines ***********************************/

#define NETWORK_MAC      {0x02U, 0x75U, 0x70U, 0x08U, 0x07U, 0x01U}
#define NETWORK_IP       {192U, 168U,  31U, 220U}  /* Board IPv4 address.     */
#define NETWORK_MASK     {255U, 255U, 255U,   0U}  /* LAN subnet mask.        */
#define NETWORK_GATEWAY  {192U, 168U,  31U,   1U}  /* Default route.          */
#define NETWORK_HOST     {192U, 168U,  31U, 131U}  /* PC running the server.  */

#define NETWORK_TCP_SOCKET       (0U)  /* Reserve socket 0 for OTA.           */
#define NETWORK_TCP_PORT      (5000U)  /* Remote TCP port.                    */
#define NETWORK_CONNECT_MS   (15000U)  /* Maximum TCP handshake time.         */
#define NETWORK_SEND_MS       (5000U)  /* Maximum wait for SEND_OK.           */
#define NETWORK_POLL_MS         (10U)  /* TCP service and command interval.   */
#define NETWORK_LINK_MS        (250U)  /* PHY polling without a session.      */
#define NETWORK_RETRY_MS      (3000U)  /* Delay after setup or socket errors. */
#define NETWORK_BUFFER_BYTES   (256U)  /* One pending binary echo chunk.      */

/********************************** Defines ***********************************/

#endif  /* __NETWORK_CONFIG_H__ */
