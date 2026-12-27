/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file debug_config.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Select the CM7 debug output and EasyLogger switch.
 *
 * Processing flow:
 *
 * Use RTT channel 0 by default or select USART1 at compile time.
 * Keep the same logging switch in the debug and EasyLogger ports.
 *
 * @version v0.8.3 2026-12-25
 *
 * @note 1 tab == 4 spaces! HSEM1 serializes output to the selected transport.
 *
 ******************************************************************************/

#ifndef __DEBUG_CONFIG_H__
#define __DEBUG_CONFIG_H__

/********************************** Defines ***********************************/

#define DEBUG_HSEM_ID     (1U)    /* Startup and output lock.                 */
#define DEBUG_OUTPUT_UART (0U)    /* Shared USART1.                           */
#define DEBUG_OUTPUT_RTT  (1U)    /* Shared RTT channel 0.                    */

#ifndef DEBUG_OUTPUT_MODE
#define DEBUG_OUTPUT_MODE DEBUG_OUTPUT_RTT
#endif  /* DEBUG_OUTPUT_MODE */

#ifndef DEBUG_LOG_ENABLE
#define DEBUG_LOG_ENABLE  (1U)    /* Enable debug output on this core.        */
#endif  /* DEBUG_LOG_ENABLE */

/********************************** Defines ***********************************/

#endif  /* __DEBUG_CONFIG_H__ */
