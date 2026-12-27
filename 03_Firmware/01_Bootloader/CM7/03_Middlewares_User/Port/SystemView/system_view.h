/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file system_view.h
 *
 * @par dependencies
 * - stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Configure bare-metal SystemView startup on CM7.
 *
 * Processing flow:
 *
 * Initialize once on CM7. Call the SEGGER event APIs directly after
 * setup. Interrupts that can fire earlier must check the local ready flag.
 *
 * @version v1.0 2026-12-23
 *
 * @note 1 tab == 4 spaces! Use TIM2 as the timestamp source.
 *
 ******************************************************************************/

#ifndef __COMMON_SYSTEM_VIEW_H__
#define __COMMON_SYSTEM_VIEW_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#ifndef SYSTEM_VIEW_ENABLE
#define SYSTEM_VIEW_ENABLE      (1U)  /* Trace independently of logging.      */
#endif  /* SYSTEM_VIEW_ENABLE */

#define SYSTEM_VIEW_MARKER_LOOP (1U)  /* Main loop work before HAL_Delay.     */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

#if SYSTEM_VIEW_ENABLE
/* Set by SystemView_Init on this core. Read only from interrupt handlers. */
extern volatile uint8_t g_system_view_ready;

/**
 * @brief Register this core's recorder with the shared RTT control block.
 *
 * @return int : Initialization result.
 * @return int : Operation status.
 * @retval 0  Ready for host commands.
 * @retval -1 Timer stopped or RTT channel unavailable.
 *
 * @note Start TIM2 and initialize RTT before calling this function.
 */
int SystemView_Init(void);
#endif  /* SYSTEM_VIEW_ENABLE */

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __COMMON_SYSTEM_VIEW_H__ */
