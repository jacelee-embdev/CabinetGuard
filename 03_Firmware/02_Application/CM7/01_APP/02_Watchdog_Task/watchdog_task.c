/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file watchdog_task.c
 *
 * @par dependencies
 * - watchdog_task.h, stdint.h
 * - FreeRTOS.h, task.h
 * - main.h, debug.h, elog.h, elog_init.h
 * - bsp_watchdog.h, eeprom_partition_mgr.h, flash_partition_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Run CM7 IWDG1 supervision and confirm a healthy local A/B boot.
 *
 * Processing flow:
 *
 * Allow startup, then refresh only while the default task reports progress.
 * Check the running slot before committing a pending CM7 trial. A normal
 * boot does not rewrite the EEPROM record.
 *
 * @version v0.8.5 2026-12-28
 *
 * @note 1 tab == 4 spaces! One task owns boot confirmation and IWDG1 refresh.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "watchdog_task.h"        /* Module header                            */

#include <stdint.h>               /* C standard library                       */

#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"

#include "debug.h"                /* Middleware                               */
#if DEBUG_LOG_ENABLE
#define LOG_TAG "WDG_TASK"
#include "elog.h"
#include "elog_init.h"
#include "main.h"
#endif  /* DEBUG_LOG_ENABLE */

#include "bsp_watchdog.h"         /* User modules                             */
#include "eeprom_partition_mgr.h"
#include "flash_partition_mgr.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define WDG_FEED_MS          (2000U)  /* Normal polling interval.             */
#define WDG_BOOT_GRACE_MS   (45000U)  /* Allow default task startup.          */
#define WDG_CONFIRM_MS      (50000U)  /* Minimum stable run time.             */
#define WDG_RECHECK_MS      (10000U)  /* Wait after a missed heartbeat.       */

_Static_assert(WDG_CONFIRM_MS > WDG_BOOT_GRACE_MS,
               "Confirmation requires supervision after startup");

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Confirm a pending CM7 trial only from the image being tested.
 *
 * @return None.
 *
 * @note CommitPending updates the caller's copy only after EEPROM readback.
 *       A failed save leaves the trial unconfirmed for the next boot.
 */
static void Watchdog_ConfirmBoot(void)
{
    eeprom_boot_record_t record = {0};
    const eeprom_boot_record_status_t status = EEPROMBootRecord_Load(&record);
    if (EEPROM_BOOT_RECORD_OK != status)
    {
#if DEBUG_LOG_ENABLE
        if (EEPROM_BOOT_RECORD_ERROR == status)
        {
            log_e("Cannot read the boot record for confirmation.");
        }
#endif  /* DEBUG_LOG_ENABLE */
        return;
    }

    if ((0U == (record.flags & EEPROM_BOOT_RECORD_FLAG_PENDING)) ||
        (0U == record.boot_trial))
    {
        return;
    }

    const flash_slot_t running = FlashPartition_RunningSlot();
    if ((FLASH_SLOT_INVALID == running) || (running != record.pending_slot))
    {
#if DEBUG_LOG_ENABLE
        log_w("Skipping trial confirmation: pending=%u, running=%u.",
              (unsigned int)record.pending_slot, (unsigned int)running);
#endif  /* DEBUG_LOG_ENABLE */
        return;
    }

    EEPROMBootRecord_CommitPending(&record);
    if ((running != record.active_slot) ||
        (0U != (record.flags & EEPROM_BOOT_RECORD_FLAG_PENDING)))
    {
#if DEBUG_LOG_ENABLE
        log_e("CM7 trial confirmation failed.");
#endif  /* DEBUG_LOG_ENABLE */
        return;
    }

#if DEBUG_LOG_ENABLE
    log_i("Confirmed CM7 APP %s.", (FLASH_SLOT_A == running) ? "A" : "B");
#endif  /* DEBUG_LOG_ENABLE */
}

/**
 * @brief Supervise CM7 heartbeats and confirm a healthy trial image.
 *
 * @param[in] p_argument : Unused task argument. Pass NULL.
 *
 * @return None. This task runs until reset.
 */
void Watchdog_TaskEntry(void * const p_argument)
{
    (void)p_argument;

    /* This task runs first. Set up logging before yielding to other tasks. */
#if DEBUG_LOG_ENABLE
    if (0 != Elog_Init())
    {
        Error_Handler();
    }
#endif  /* DEBUG_LOG_ENABLE */
    Watchdog_LogResetCause();

    const TickType_t start = xTaskGetTickCount();
    TickType_t stable_since = start;
    uint8_t        in_grace = 1U;
    uint8_t  checked_record = 0U;
#if DEBUG_LOG_ENABLE
    uint8_t healthy_logged = 0U;
    log_i("IWDG1 feed=%lu ms, grace=%lu ms, confirm=%lu ms.",
          (unsigned long)WDG_FEED_MS, (unsigned long)WDG_BOOT_GRACE_MS,
          (unsigned long)WDG_CONFIRM_MS);
#endif  /* DEBUG_LOG_ENABLE */

    for (;;)
    {
        /******** 1. End startup grace once, even at wrap *********/
        const TickType_t now = xTaskGetTickCount();
        if ((0U != in_grace) &&
            ((now - start) >= pdMS_TO_TICKS(WDG_BOOT_GRACE_MS)))
        {
            in_grace = 0U;
        }

        /******* 2. Require a fresh heartbeat after startup *******/
        if ((0U == in_grace) && (BSP_WDG_HEALTHY != Watchdog_CheckHealth()))
        {
#if DEBUG_LOG_ENABLE
            healthy_logged = 0U;
#endif  /* DEBUG_LOG_ENABLE */
            vTaskDelay(pdMS_TO_TICKS(WDG_RECHECK_MS));
            stable_since = xTaskGetTickCount();
            continue;
        }

        if (BSP_WDG_OK != Watchdog_Refresh())
        {
            stable_since = now;
#if DEBUG_LOG_ENABLE
            healthy_logged = 0U;
            log_e("IWDG1 refresh failed.");
#endif  /* DEBUG_LOG_ENABLE */
            vTaskDelay(pdMS_TO_TICKS(WDG_FEED_MS));
            continue;
        }

#if DEBUG_LOG_ENABLE
        if ((0U == in_grace) && (0U == healthy_logged))
        {
            log_i("Watchdog: Healthy");
            healthy_logged = 1U;
        }
#endif  /* DEBUG_LOG_ENABLE */

        /******** 3. Confirm once after a stable trial **********/
        if ((0U == checked_record) && (0U == in_grace) &&
            ((now - stable_since) >= pdMS_TO_TICKS(WDG_CONFIRM_MS)))
        {
            Watchdog_ConfirmBoot();
            checked_record = 1U;
        }

        vTaskDelay(pdMS_TO_TICKS(WDG_FEED_MS));
    }
}

/**************************** Function Definitions ****************************/
