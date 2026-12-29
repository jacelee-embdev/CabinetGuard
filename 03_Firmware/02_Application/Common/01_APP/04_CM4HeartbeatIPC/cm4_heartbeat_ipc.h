/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file cm4_heartbeat_ipc.h
 *
 * @par dependencies
 * - stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Exchange a CM4 runtime heartbeat through a single SRAM4 word.
 *
 * Processing flow:
 *
 * CM7 clears the counter before releasing CM4. Only CM4 writes it after
 * release. CM7 observes changes without clearing the counter or boot reply.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Keep the shared word aligned and non-cacheable.
 *
 ******************************************************************************/

#ifndef __CM4_HEARTBEAT_IPC_H__
#define __CM4_HEARTBEAT_IPC_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

/********************************** Includes **********************************/

/********************************* Declaring **********************************/

#if defined(CORE_CM7) == defined(CORE_CM4)
#error "Select exactly one CabinetGuard core"
#endif  /* CORE_CM7 and CORE_CM4 */

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

#if defined(CORE_CM7)
/**
 * @brief Clear a retained heartbeat before releasing CM4.
 *
 * @return None.
 *
 * @note CM4 must still be held in reset.
 */
void CM4HeartbeatIPC_Init(void);

/**
 * @brief Sample the CM4 counter without acknowledging or modifying it.
 *
 * @return uint32_t : Current heartbeat count, including zero after wrap.
 */
uint32_t CM4HeartbeatIPC_Read(void);
#else
/**
 * @brief Publish one completed CM4 health check.
 *
 * @return None.
 *
 * @note Only the CM4 heartbeat task may increment this counter.
 */
void CM4HeartbeatIPC_Publish(void);
#endif  /* CORE_CM7 */

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __CM4_HEARTBEAT_IPC_H__ */
