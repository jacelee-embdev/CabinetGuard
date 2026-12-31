/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_coordinator.c
 *
 * @par dependencies
 * - ota_coordinator.h, FreeRTOS.h, task.h, debug.h
 * - cm4_hold_ipc.h, cm4_heartbeat_ipc.h, cm4_boot_mgr.h, stm32h7xx.h
 *
 * @brief CM7 integration point for the CM4 hold protocol during Bank 2 OTA.
 *
 * @version v0.8.9 2026-12-31
 ******************************************************************************/

/********************************** Includes **********************************/

#include "ota_coordinator.h"      /* Module header                            */

#include "stm32h7xx.h"
#include "FreeRTOS.h"
#include "task.h"

#include "debug.h"                /* Middleware                               */

#include "cm4_hold_ipc.h"         /* User modules                             */
#include "cm4_heartbeat_ipc.h"
#include "cm4_boot_mgr.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define OTA_HANDSHAKE_MS   (300U)
#define OTA_RELEASE_MS    (1000U)  /* Includes scheduling after the ACK. */
#define OTA_RECOVERY_MS   (5000U)  /* 2 s publisher plus 2 s watchdog poll. */

_Static_assert(CM4_HOLD_IPC_HSEM_ID != DEBUG_HSEM_ID,
               "CM4 OTA wakeup and debug output must use different HSEMs");
_Static_assert(1000U == configTICK_RATE_HZ, "Coordinator requires a 1 ms tick");

/**************************** Variable Definitions ****************************/

/* Protect state updates only. IPC waits must yield to the watchdog. */
static ota_cm4_state_t sg_state = OTA_CM4_OFFLINE;
static TaskHandle_t sg_owner = NULL;
static TickType_t sg_started = 0U;
static TickType_t sg_limit = 0U;
static uint32_t sg_heartbeat = 0U;
static uint32_t sg_hold_id = 0U;

/**************************** Function Definitions ****************************/

ota_cm4_state_t OTACoordinator_State(void)
{
    taskENTER_CRITICAL();
    const ota_cm4_state_t state = sg_state;
    taskEXIT_CRITICAL();
    return state;
}

bool OTACoordinator_Begin(const uint32_t limit_ms)
{
    if ((0U == limit_ms) || (limit_ms > OTA_CM4_MAX_HOLD_MS))
    {
        return false;
    }

    taskENTER_CRITICAL();
    if (OTA_CM4_READY != sg_state)
    {
        taskEXIT_CRITICAL();
        return false;
    }
    sg_owner = xTaskGetCurrentTaskHandle();
    sg_state = OTA_CM4_REQUESTING;
    taskEXIT_CRITICAL();

    const cm4_hold_ipc_status_t status =
        CM4HoldIPC_Request(OTA_HANDSHAKE_MS);

    taskENTER_CRITICAL();
    if ((CM4_HOLD_IPC_OK != status) || !CM4HoldIPC_IsHeld())
    {
        /* No exemption on a failed request, including legacy CM4 firmware.
         * IPC cancels timed-out requests and rejects an outstanding release. */
        sg_owner = NULL;
        sg_state = OTA_CM4_READY;
        taskEXIT_CRITICAL();
        return false;
    }
    sg_heartbeat = CM4HeartbeatIPC_Read();
    sg_started = xTaskGetTickCount();
    sg_limit = limit_ms;
    /* Zero always means access denied, including across counter wrap. */
    if (0U == ++sg_hold_id)
    {
        ++sg_hold_id;
    }
    sg_state = OTA_CM4_HELD;
    taskEXIT_CRITICAL();
    return true;
}

/** Both the owner and the watchdog must reject a late or lost hold. */
static bool OTA_HoldValid(const uint32_t counter)
{
    return ((xTaskGetTickCount() - sg_started) < sg_limit) &&
           (counter == sg_heartbeat) && CM4HoldIPC_IsHeld();
}

uint32_t OTACoordinator_CM4Access(const flash_slot_t target)
{
    uint32_t id = 0U;
    taskENTER_CRITICAL();
    /* READY is reached only after the boot reply matched the requested slot. */
    if ((OTA_CM4_HELD == sg_state) &&
        (sg_owner == xTaskGetCurrentTaskHandle()) &&
        ((FLASH_SLOT_A == target) || (FLASH_SLOT_B == target)) &&
        (target == FlashPartition_InactiveSlot(CM4BootMgr_TargetSlot())) &&
        OTA_HoldValid(CM4HeartbeatIPC_Read()))
    {
        id = sg_hold_id;
    }
    taskEXIT_CRITICAL();
    return id;
}

bool OTACoordinator_End(void)
{
    taskENTER_CRITICAL();
    if ((OTA_CM4_HELD != sg_state) ||
        (sg_owner != xTaskGetCurrentTaskHandle()))
    {
        taskEXIT_CRITICAL();
        return false;
    }
    /* A timed-out Flash command may still be running. Never resume CM4
     * with a busy bank or a partially filled Flash word. */
    const uint32_t busy = FLASH_SR_QW | FLASH_SR_BSY | FLASH_SR_WBNE;
    if (!OTA_HoldValid(CM4HeartbeatIPC_Read()) || (0U != (FLASH->SR2 & busy)))
    {
        sg_state = OTA_CM4_FAULT;
        taskEXIT_CRITICAL();
        return false;
    }
    sg_started = xTaskGetTickCount();
    sg_state = OTA_CM4_RELEASING;
    taskEXIT_CRITICAL();

    const cm4_hold_ipc_status_t status =
        CM4HoldIPC_Release(OTA_HANDSHAKE_MS);

    taskENTER_CRITICAL();
    const TickType_t now = xTaskGetTickCount();
    const bool released = (OTA_CM4_RELEASING == sg_state) &&
                          (CM4_HOLD_IPC_OK == status) &&
                          ((now - sg_started) < OTA_RELEASE_MS);
    sg_owner = NULL;
    sg_started = now;
    sg_heartbeat = CM4HeartbeatIPC_Read();
    sg_state = released ? OTA_CM4_RECOVERING : OTA_CM4_FAULT;
    taskEXIT_CRITICAL();
    return released;
}

ota_cm4_watch_t OTACoordinator_Supervise(const uint32_t counter)
{
    ota_cm4_watch_t action = OTA_CM4_CHECK;
    taskENTER_CRITICAL();
    const TickType_t elapsed = xTaskGetTickCount() - sg_started;
    switch (sg_state)
    {
        case OTA_CM4_OFFLINE:
            if (0U != counter)
            {
                sg_state = OTA_CM4_READY;
            }
            break;
        case OTA_CM4_READY:
        case OTA_CM4_REQUESTING:
            /* A request alone must never suppress heartbeat checks. */
            break;
        case OTA_CM4_HELD:
            action = OTA_HoldValid(counter) ? OTA_CM4_PAUSE : OTA_CM4_FAILED;
            break;
        case OTA_CM4_RELEASING:
            action = (elapsed < OTA_RELEASE_MS) ? OTA_CM4_PAUSE :
                                                  OTA_CM4_FAILED;
            break;
        case OTA_CM4_RECOVERING:
            if (elapsed >= OTA_RECOVERY_MS)
            {
                action = OTA_CM4_FAILED;
            }
            else if (counter != sg_heartbeat)
            {
                sg_state = OTA_CM4_READY;
                action = OTA_CM4_RESUMED;
            }
            else
            {
                action = OTA_CM4_PAUSE;
            }
            break;
        default:
            action = OTA_CM4_FAILED;
            break;
    }
    if (OTA_CM4_FAILED == action)
    {
        /* Never wake the core under an owner that may still be writing. */
        sg_state = OTA_CM4_FAULT;
    }
    taskEXIT_CRITICAL();
    return action;
}

/**************************** Function Definitions ****************************/
