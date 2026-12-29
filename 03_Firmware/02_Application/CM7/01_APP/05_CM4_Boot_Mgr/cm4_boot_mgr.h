/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file cm4_boot_mgr.h
 *
 * @par dependencies
 * - stdint.h
 * - flash_partition_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Manage a single CM4 boot attempt from the CM7 application.
 *
 * Processing flow:
 *
 * Start CM4 once after EEPROM initialization. The CM7 watchdog task polls
 * for the startup reply and requests a reset if a trial fails.
 *
 * @version v0.8.6 2026-12-29
 *
 * @note 1 tab == 4 spaces! Single owner. Serialize boot record updates.
 *
 ******************************************************************************/

#ifndef __CM4_BOOT_MGR_H__
#define __CM4_BOOT_MGR_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

#include "flash_partition_mgr.h"  /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef enum cm4_boot_mgr_status
{
    CM4_BOOT_MGR_IDLE          =  0,  /* Start has not run.                   */
    CM4_BOOT_MGR_WAIT_ALIVE    =  2,  /* Waiting for the CM4 startup reply.   */
    CM4_BOOT_MGR_RUNNING       =  3,  /* Existing image acknowledged.         */
    CM4_BOOT_MGR_CONFIRMED     =  4,  /* New slot committed to EEPROM.        */
    CM4_BOOT_MGR_ERROR_PARAM   = -1,  /* Invalid timeout.                     */
    CM4_BOOT_MGR_ERROR_POLICY  = -2,  /* CM4 was already enabled.             */
    CM4_BOOT_MGR_ERROR_RECORD  = -3,  /* Cannot load or save the record.      */
    CM4_BOOT_MGR_ERROR_SLOT    = -4,  /* No valid boot target.                */
    CM4_BOOT_MGR_ERROR_STUB    = -5,  /* Read the stub code through IPC.      */
    CM4_BOOT_MGR_ERROR_TIMEOUT = -6,  /* Startup deadline expired.            */
    CM4_BOOT_MGR_ERROR_REPLY   = -7,  /* Invalid or mismatched reply.         */
    CM4_BOOT_MGR_ERROR_TRIAL   = -8,  /* Pending image changed.               */
} cm4_boot_mgr_status_t;  /* Current state or terminal error */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Select a slot, publish the request and start CM4 from its stub.
 * @param[in] timeout_ms : Total startup budget in ms, 1 through INT32_MAX.
 * @return cm4_boot_mgr_status_t : WAIT_ALIVE or a startup error.
 * @note Call from CM7 main with EEPROM, HAL tick and SRAM4 ready. Repeated
 *       calls return the current state without spending another trial.
 */
cm4_boot_mgr_status_t CM4BootMgr_Start(uint32_t timeout_ms);

/**
 * @brief Advance startup and confirm only a matching, live trial image.
 * @return cm4_boot_mgr_status_t : Current state. Terminal results persist.
 * @note Poll from one task with a period shorter than the startup budget.
 *       No busy wait. EEPROM confirmation uses synchronous driver calls.
 */
cm4_boot_mgr_status_t CM4BootMgr_Poll(void);

/**
 * @brief Identify the selected target for CM7 diagnostics.
 * @return flash_slot_t : Requested slot or FLASH_SLOT_INVALID before release.
 */
flash_slot_t CM4BootMgr_TargetSlot(void);

/**
 * @brief Tell the watchdog owner whether a trial failed after CM4 release.
 * @retval 1 A reset can advance trial accounting on the next boot.
 * @retval 0 No failed trial. Do not reset solely for this boot attempt.
 */
int CM4BootMgr_NeedsReset(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __CM4_BOOT_MGR_H__ */
