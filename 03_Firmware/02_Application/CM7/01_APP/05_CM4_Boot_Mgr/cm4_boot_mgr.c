/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file cm4_boot_mgr.c
 *
 * @par dependencies
 * - cm4_boot_mgr.h
 * - stdint.h
 * - stm32h7xx_hal.h
 * - cm4_boot_ipc.h, cm4_heartbeat_ipc.h, cm4_hold_ipc.h, eeprom_partition_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Select, release and supervise a CM4 image from CM7.
 *
 * Processing flow:
 *
 * Charge a trial once through the EEPROM manager. Publish the selected
 * address before enabling CM4. Confirm a trial only after the boot stub
 * reports the jump and the CM4 application acknowledges the selected slot.
 *
 * @version v0.8.6 2026-12-29
 *
 * @note 1 tab == 4 spaces! Run once per system boot. No task is created.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "cm4_boot_mgr.h"         /* Module header                            */

#include <stdint.h>               /* C standard library                       */

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "cm4_boot_ipc.h"         /* User modules                             */
#include "cm4_heartbeat_ipc.h"
#include "cm4_hold_ipc.h"
#include "eeprom_partition_mgr.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#if !defined(CORE_CM7) || defined(CORE_CM4)
#error "Build the CM4 boot manager for CM7 only"
#endif  /* CORE_CM7 */

typedef struct cm4_boot_attempt
{
    cm4_boot_mgr_status_t      state;  /* Current or terminal result.         */
    flash_slot_t                slot;  /* Requested CM4 image.                */
    uint32_t              started_ms;  /* HAL tick at release.                */
    uint32_t              timeout_ms;  /* Total startup budget.               */
    uint32_t                 version;  /* Pending image version.              */
    uint32_t              size_bytes;  /* Pending image length.               */
    uint32_t                   crc32;  /* Pending image checksum.             */
    uint8_t                remaining;  /* Trial count after selection.        */
} cm4_boot_attempt_t;  /* One CM4 launch owned by CM7 */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static cm4_boot_attempt_t sg_attempt =
{
    .state =  CM4_BOOT_MGR_IDLE,
    .slot  = FLASH_SLOT_INVALID,
};

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Confirm the original trial without overwriting newer CM7 metadata.
 * @return cm4_boot_mgr_status_t : Confirmed, changed trial or storage error.
 */
static cm4_boot_mgr_status_t CM4BootMgr_ConfirmTrial(void)
{
    /********* 1. Reload the latest shared record *********/
    eeprom_boot_record_t record = {0};
    if (EEPROM_BOOT_RECORD_OK != EEPROMBootRecord_Load(&record))
    {
        return CM4_BOOT_MGR_ERROR_RECORD;
    }

    /****** 2. Reject a replaced or cancelled trial *******/
    const flash_slot_t slot = sg_attempt.slot;
    if (((FLASH_SLOT_A != slot) && (FLASH_SLOT_B != slot)) ||
        (0U == (record.cm4_flags & EEPROM_BOOT_RECORD_FLAG_CM4_PENDING)) ||
        (slot != record.cm4_pending_slot) ||
        (sg_attempt.remaining != record.cm4_boot_trial) ||
        (sg_attempt.version != record.cm4_app_version[slot]) ||
        (sg_attempt.size_bytes != record.cm4_app_size[slot]) ||
        (sg_attempt.crc32 != record.cm4_app_crc[slot]))
    {
        return CM4_BOOT_MGR_ERROR_TRIAL;
    }

    /** 3. Check the result of EEPROM write and readback **/
    EEPROMBootRecord_CommitCM4Pending(&record);
    if ((slot != record.cm4_active_slot) || (0U != record.cm4_boot_trial) ||
        (0U != (record.cm4_flags & EEPROM_BOOT_RECORD_FLAG_CM4_PENDING)))
    {
        return CM4_BOOT_MGR_ERROR_RECORD;
    }

    return CM4_BOOT_MGR_CONFIRMED;
}

/**
 * @brief Prepare one CM4 launch before the CM7 scheduler starts.
 * @param[in] timeout_ms : Total time allowed for CM4 startup in milliseconds.
 * @return cm4_boot_mgr_status_t : Initial state or previous attempt result.
 */
cm4_boot_mgr_status_t CM4BootMgr_Start(const uint32_t timeout_ms)
{
    /** 1. Protect a running peer and the trial counter ***/
    if (CM4_BOOT_MGR_IDLE != sg_attempt.state)
    {
        return sg_attempt.state;
    }
    if ((0U == timeout_ms) || (timeout_ms > INT32_MAX))
    {
        return CM4_BOOT_MGR_ERROR_PARAM;
    }
    if ((0U != (FLASH->OPTSR_CUR & FLASH_OPTSR_BCM4)) ||
        (0U != (RCC->GCR & RCC_GCR_BOOT_C2)))
    {
        sg_attempt.state = CM4_BOOT_MGR_ERROR_POLICY;
        return sg_attempt.state;
    }

    /**** 2. Account for a pending trial or roll back *****/
    eeprom_boot_record_t record = {0};
    const eeprom_boot_record_status_t status = EEPROMBootRecord_Load(&record);
    if ((EEPROM_BOOT_RECORD_OK != status) &&
        (EEPROM_BOOT_RECORD_DEFAULTS != status))
    {
        sg_attempt.state = CM4_BOOT_MGR_ERROR_RECORD;
        return sg_attempt.state;
    }

    const flash_slot_t slot = EEPROMBootRecord_PrepareCM4Boot(&record);
    if ((FLASH_SLOT_A != slot) && (FLASH_SLOT_B != slot))
    {
        sg_attempt.state = CM4_BOOT_MGR_ERROR_SLOT;
        return sg_attempt.state;
    }

    /* A fallback to the active slot must never confirm a pending peer. */
    if ((0U != (record.cm4_flags & EEPROM_BOOT_RECORD_FLAG_CM4_PENDING)) &&
        (slot == record.cm4_pending_slot))
    {
        if ((0U == record.cm4_boot_trial) || (slot == record.cm4_active_slot))
        {
            sg_attempt.state = CM4_BOOT_MGR_ERROR_TRIAL;
            return sg_attempt.state;
        }

        sg_attempt.version    = record.cm4_app_version[slot];
        sg_attempt.size_bytes =    record.cm4_app_size[slot];
        sg_attempt.crc32      =     record.cm4_app_crc[slot];
        sg_attempt.remaining  =        record.cm4_boot_trial;
    }

    /**** 3. Publish the request before releasing CM4 *****/
    if (CM4_BOOT_IPC_OK != CM4BootIPC_PostRequest(slot))
    {
        sg_attempt.state = CM4_BOOT_MGR_ERROR_SLOT;
        return sg_attempt.state;
    }

    sg_attempt.slot       =                   slot;
    sg_attempt.timeout_ms =             timeout_ms;
    sg_attempt.started_ms =          HAL_GetTick();
    sg_attempt.state      = CM4_BOOT_MGR_WAIT_ALIVE;
    CM4HeartbeatIPC_Init();
    CM4HoldIPC_Init();
    HAL_RCCEx_EnableBootCore(RCC_BOOT_C2);

    return sg_attempt.state;
}

/**
 * @brief Check boot stub progress and the slot reported by the CM4 task.
 * @return cm4_boot_mgr_status_t : Next state of the current boot attempt.
 */
static cm4_boot_mgr_status_t CM4BootMgr_CheckProgress(void)
{
    /******** 1. Check for a stub fault or timeout ********/
    const boot_stub_status_t stub = CM4BootIPC_ReadStubStatus();
    if (stub < BOOT_STUB_IDLE)
    {
        return CM4_BOOT_MGR_ERROR_STUB;
    }
    if ((HAL_GetTick() - sg_attempt.started_ms) >= sg_attempt.timeout_ms)
    {
        return CM4_BOOT_MGR_ERROR_TIMEOUT;
    }

    /** 2. Wait for the stub to start the selected image **/
    if (BOOT_STUB_JUMPING != stub)
    {
        return CM4_BOOT_MGR_WAIT_ALIVE;
    }

    /****** 3. Match the actual image to the request ******/
    flash_slot_t running = FLASH_SLOT_INVALID;
    const cm4_boot_ipc_status_t reply = CM4BootIPC_TakeAlive(&running);
    if (CM4_BOOT_IPC_PENDING == reply)
    {
        return CM4_BOOT_MGR_WAIT_ALIVE;
    }
    if ((CM4_BOOT_IPC_OK != reply) || (running != sg_attempt.slot))
    {
        return CM4_BOOT_MGR_ERROR_REPLY;
    }
    if (0U == sg_attempt.remaining)
    {
        return CM4_BOOT_MGR_RUNNING;
    }

    return CM4BootMgr_ConfirmTrial();
}

/**
 * @brief Advance an active attempt once from the watchdog task.
 * @return cm4_boot_mgr_status_t : Current state or latched terminal result.
 */
cm4_boot_mgr_status_t CM4BootMgr_Poll(void)
{
    if (CM4_BOOT_MGR_WAIT_ALIVE == sg_attempt.state)
    {
        sg_attempt.state = CM4BootMgr_CheckProgress();
    }

    return sg_attempt.state;
}

/**
 * @brief Return the requested slot independently of the startup result.
 * @return flash_slot_t : Selected slot or FLASH_SLOT_INVALID.
 */
flash_slot_t CM4BootMgr_TargetSlot(void)
{
    return sg_attempt.slot;
}

/**
 * @brief Limit automatic recovery requests to failed trials.
 * @return int : One for a failed trial, zero otherwise.
 */
int CM4BootMgr_NeedsReset(void)
{
    return (FLASH_SLOT_INVALID != sg_attempt.slot) &&
           (0U != sg_attempt.remaining) &&
           (sg_attempt.state < CM4_BOOT_MGR_IDLE);
}

/**************************** Function Definitions ****************************/
