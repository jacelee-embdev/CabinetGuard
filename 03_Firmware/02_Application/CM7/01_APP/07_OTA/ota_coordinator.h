/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_coordinator.h
 *
 * @brief CM7 coordination of CM4 runtime holds and watchdog supervision.
 *
 * @version v0.8.9 2026-12-31
 ******************************************************************************/

#ifndef __OTA_COORDINATOR_H__
#define __OTA_COORDINATOR_H__

#if !defined(CORE_CM7) || defined(CORE_CM4)
#error "Build the OTA coordinator for CM7 only"
#endif  /* CORE_CM7 and CORE_CM4 */

#include <stdbool.h>
#include <stdint.h>

#include "flash_partition_mgr.h"

/********************************** Defines ***********************************/

/* Bound the total hold independently of the network inactivity timer. */
#define OTA_CM4_MAX_HOLD_MS (120000U)

typedef enum ota_cm4_state
{
    OTA_CM4_OFFLINE = 0,  /* Await successful boot and first heartbeat. */
    OTA_CM4_READY,
    OTA_CM4_REQUESTING,
    OTA_CM4_HELD,
    OTA_CM4_RELEASING,
    OTA_CM4_RECOVERING,
    OTA_CM4_FAULT,        /* Latched until reset. */
} ota_cm4_state_t;

typedef enum ota_cm4_watch
{
    OTA_CM4_CHECK = 0,  /* Normal heartbeat supervision. */
    OTA_CM4_PAUSE,      /* Bounded hold or wakeup in progress. */
    OTA_CM4_RESUMED,    /* First fresh heartbeat after release. */
    OTA_CM4_FAILED,     /* Stop feeding IWDG1. */
} ota_cm4_watch_t;

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Acquire exclusive access to a confirmed CM4 hold from task context.
 * @param[in] limit_ms : Nonzero hard deadline, at most OTA_CM4_MAX_HOLD_MS.
 * @return True only after CM4 acknowledges from SRAM.
 */
bool OTACoordinator_Begin(uint32_t limit_ms);

/**
 * @brief Identify the current owner's permission to access a CM4 slot.
 * @return Nonzero hold number only for the inactive slot during this hold.
 * @note Recheck the same number before each Bank 2 operation.
 */
uint32_t OTACoordinator_CM4Access(flash_slot_t target);

/**
 * @brief Release from the owning task after normal completion or abort.
 * @return True on release ACK. Wait for READY before another hold.
 * @note Finish all Bank 2 operations before calling this function.
 */
bool OTACoordinator_End(void);

/** Read the current state without advancing the recovery handshake. */
ota_cm4_state_t OTACoordinator_State(void);

/**
 * @brief Evaluate the hold deadline and heartbeat policy without blocking.
 * @param[in] counter : Current CM4 heartbeat sample.
 * @return Action for this watchdog cycle. Only the watchdog task calls this
 *         function, after the boot manager has verified the CM4 startup.
 */
ota_cm4_watch_t OTACoordinator_Supervise(uint32_t counter);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

#endif  /* __OTA_COORDINATOR_H__ */
