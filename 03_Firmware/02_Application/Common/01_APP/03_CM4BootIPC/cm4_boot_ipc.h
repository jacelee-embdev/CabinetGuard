/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file cm4_boot_ipc.h
 *
 * @par dependencies
 * - flash_partition_mgr.h
 * - boot_stub.h (CM7 only)
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Exchange one CM4 boot request and one application reply in SRAM4.
 *
 * Processing flow:
 *
 * CM7 posts a slot before releasing CM4 and reads the stub status.
 * After self-test, CM4 publishes its linked slot. CM7 consumes it once.
 *
 * @version v0.8.6 2026-12-29
 *
 * @note 1 tab == 4 spaces! Map the SRAM4 control area as non-cacheable.
 *
 ******************************************************************************/

#ifndef __CM4_BOOT_IPC_H__
#define __CM4_BOOT_IPC_H__

/********************************** Includes **********************************/

#include "flash_partition_mgr.h"  /* User modules                             */
#if defined(CORE_CM7)
#include "boot_stub.h"
#endif  /* CORE_CM7 */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#if defined(CORE_CM7) == defined(CORE_CM4)
#error "Select exactly one CabinetGuard core"
#endif  /* CORE_CM7 and CORE_CM4 */

typedef enum cm4_boot_ipc_status
{
    CM4_BOOT_IPC_OK           =  0,  /* Exchange completed.                   */
    CM4_BOOT_IPC_PENDING      =  1,  /* No reply yet.                         */
    CM4_BOOT_IPC_ERROR_SLOT   = -1,  /* Invalid CM4 slot.                     */
    CM4_BOOT_IPC_ERROR_PARAM  = -2,  /* Missing output buffer.                */
    CM4_BOOT_IPC_ERROR_TAG    = -3,  /* Unexpected reply tag.                 */
} cm4_boot_ipc_status_t;  /* Result of one SRAM4 operation */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

#if defined(CORE_CM7)
/**
 * @brief Clear stale feedback and publish the selected CM4 vector base.
 * @param[in] slot : CM4 application slot selected by the boot manager.
 * @retval CM4_BOOT_IPC_OK         The request is visible to the stub.
 * @retval CM4_BOOT_IPC_ERROR_SLOT Invalid slot. SRAM4 is unchanged.
 * @note The caller must keep CM4 held until this function succeeds.
 */
cm4_boot_ipc_status_t CM4BootIPC_PostRequest(flash_slot_t slot);

/**
 * @brief Read the latest CM4 stub status without consuming it.
 * @return boot_stub_status_t : Stub progress or error code.
 * @note Unknown values are reported as BOOT_STUB_INVALID_STATE.
 */
boot_stub_status_t CM4BootIPC_ReadStubStatus(void);

/**
 * @brief Consume one reply from the CM4 application.
 * @param[out] p_slot : Running slot on success, otherwise FLASH_SLOT_INVALID.
 * @retval CM4_BOOT_IPC_OK          A valid reply was consumed.
 * @retval CM4_BOOT_IPC_PENDING     CM4 has not published a reply.
 * @retval CM4_BOOT_IPC_ERROR_PARAM Missing output pointer.
 * @retval CM4_BOOT_IPC_ERROR_TAG   Invalid reply tag.
 * @retval CM4_BOOT_IPC_ERROR_SLOT  Invalid running slot.
 */
cm4_boot_ipc_status_t CM4BootIPC_TakeAlive(flash_slot_t * const p_slot);

#else
/**
 * @brief Report the actual linked slot once after CM4 startup checks pass.
 * @retval CM4_BOOT_IPC_OK         The reply is visible to CM7.
 * @retval CM4_BOOT_IPC_ERROR_SLOT The image is outside both CM4 slots.
 */
cm4_boot_ipc_status_t CM4BootIPC_ReportAlive(void);
#endif  /* CORE_CM7 */

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __CM4_BOOT_IPC_H__ */
