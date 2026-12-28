/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file debug.h
 *
 * @par dependencies
 * - stddef.h
 * - debug_config.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM7 bootloader debug output interface.
 *
 * Processing flow:
 *
 * Call Debug_Init after enabling the HSEM clock and before using stdout.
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

#include "debug_config.h"         /* Port configuration                       */

/********************************** Includes **********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Reuse a valid RTT control block or initialize it once on CM7.
 *
 * @return int : Operation status.
 * @retval 0  The shared RTT terminal is ready.
 * @retval -1 The control block failed validation after initialization.
 *
 * @note Call after MPU setup and before starting SystemView.
 */
int Debug_RttInit(void);

/**
 * @brief Prepare this core's output before its first call to printf.
 *
 * @return int : Operation status.
 * @retval 0  Output initialized or disabled.
 * @retval -1 The HSEM clock or stdout buffer is unavailable.
 *
 * @note CM7 initializes the shared RTT block before calling Debug_Init.
 *       Keep the RTT control block valid across the jump to App A.
 */
int Debug_Init(void);

/**
 * @brief Write one buffer under the inter-core lock.
 *
 * @param[in] p_data : Readable bytes, required for nonzero size.
 * @param[in] size   : Byte count, at most INT_MAX.
 *
 * @return Byte count on success, zero for empty or disabled output.
 * @retval -1 Invalid input, unsafe context, timeout or output failure.
 *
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
