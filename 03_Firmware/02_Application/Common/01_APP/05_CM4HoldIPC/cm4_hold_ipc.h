/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file cm4_hold_ipc.h
 *
 * @brief Coordinate CM4 STOP and recovery through SRAM4 and HSEM0.
 *
 * CM7 owns the request word and CM4 owns the acknowledgement word.
 * Both words lie in the non-cacheable IPC page between the CM4 boot
 * address and the CM7 jump flag. Odd requests hold CM4, even ones release
 * it. Each acknowledgement echoes the corresponding request number.
 *
 * @version v0.8.9 2026-12-31
 ******************************************************************************/

#ifndef __CM4_HOLD_IPC_H__
#define __CM4_HOLD_IPC_H__

/********************************** Includes **********************************/

#include <stdbool.h>              /* C standard library                       */
#include <stdint.h>

/********************************** Includes **********************************/

#if defined(CORE_CM7) == defined(CORE_CM4)
#error "Select exactly one CabinetGuard core"
#endif  /* CORE_CM7 and CORE_CM4 */

/********************************** Defines ***********************************/

#define CM4_HOLD_IPC_REQ_ADDR (0x3800F018U)  /* CM7 to CM4 request.           */
#define CM4_HOLD_IPC_ACK_ADDR (0x3800F01CU)  /* CM4 to CM7 acknowledgement.   */
#define CM4_HOLD_IPC_HSEM_ID           (0U)  /* CM4 wakeup after a hold.      */

#if defined(CORE_CM7)
typedef enum cm4_hold_ipc_status
{
    CM4_HOLD_IPC_OK            =  0,  /* Requested state reached.             */
    CM4_HOLD_IPC_ERROR_PARAM   = -1,  /* Invalid timeout.                     */
    CM4_HOLD_IPC_BUSY          = -2,  /* Previous exchange still active.      */
    CM4_HOLD_IPC_TIMEOUT       = -3,  /* Hold cancelled and acknowledged.     */
    CM4_HOLD_IPC_RELEASE_ERROR = -4,  /* Resume not confirmed.                */
} cm4_hold_ipc_status_t;  /* CM7 handshake result */
#endif  /* CORE_CM7 */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

#if defined(CORE_CM7)
/** Clear retained words once, before CM7 starts CM4. */
void CM4HoldIPC_Init(void);

/**
 * @brief Request STOP from a single CM7 owner task.
 * @param[in] timeout_ms : Nonzero budget per phase, at most INT32_MAX.
 * @return CM4_HOLD_IPC_OK once CM4 acknowledges from its SRAM STOP loop.
 * @note A timeout starts a separate bounded cancellation handshake.
 */
cm4_hold_ipc_status_t CM4HoldIPC_Request(uint32_t timeout_ms);

/**
 * @brief Cancel the hold and wake CM4. Safe to retry after a timeout.
 * @param[in] timeout_ms : Nonzero budget in ms, at most INT32_MAX.
 * @return CM4_HOLD_IPC_OK once CM4 has acknowledged the release.
 */
cm4_hold_ipc_status_t CM4HoldIPC_Release(uint32_t timeout_ms);

/** True while CM4 acknowledges the current hold from its SRAM STOP loop. */
bool CM4HoldIPC_IsHeld(void);
#else
/** Poll from the CM4 hold task. Return to the task after release. */
void CM4HoldIPC_Service(void);
#endif  /* CORE_CM7 */

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __CM4_HOLD_IPC_H__ */
