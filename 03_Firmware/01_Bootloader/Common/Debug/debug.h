/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file debug.h
 *
 * @par dependencies
 * - stddef.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declares the debug output interface shared by CM7 and CM4.
 *
 * Processing flow:
 *
 * Call Debug_Init once on each core before using stdout.
 * Use printf for formatted text or Debug_Write for a complete byte buffer.
 *
 * @version v1.0 2026-12-22
 *
 * @note 1 tab == 4 spaces! HSEM1 protects one write per acquisition.
 *
 ******************************************************************************/

#ifndef __COMMON_DEBUG_H__
#define __COMMON_DEBUG_H__

/********************************** Includes **********************************/

#include <stddef.h>               /* C standard library                       */

/********************************** Includes **********************************/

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

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

#if defined(CORE_CM7)
/**
 * @brief Reuse a valid RTT control block or initialize it once on CM7.
 * @retval 0  The shared RTT terminal is ready.
 * @retval -1 The control block failed validation after initialization.
 * @note Call after MPU setup and before SystemView or either core uses RTT.
 */
int Debug_RttInit(void);
#endif  /* CORE_CM7 */

/**
 * @brief Prepare this core's output before its first call to printf.
 * @retval 0  Output initialized or disabled.
 * @retval -1 The HSEM clock or stdout buffer is unavailable.
 * @note CM7 initializes the shared RTT block before calling Debug_Init.
 *       Both cores must select the same output mode and logging state.
 */
int Debug_Init(void);

/**
 * @brief Write one buffer under the inter-core lock.
 * @param[in] p_data : Readable bytes, required for nonzero size.
 * @param[in] size   : Byte count, at most INT_MAX.
 * @return Byte count on success, zero for empty or disabled output.
 * @retval -1 Invalid input, unsafe context, timeout or output failure.
 * @note Call from the main loop with a running HAL tick. A UART timeout may
 *       leave a partial record. RTT skips the buffer if it does not fit.
 *       One printf may issue several writes.
 */
int Debug_Write(const void * const p_data, const size_t size);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __COMMON_DEBUG_H__ */
