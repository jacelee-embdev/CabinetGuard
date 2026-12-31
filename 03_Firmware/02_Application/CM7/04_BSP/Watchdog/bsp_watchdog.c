/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_watchdog.c
 *
 * @par dependencies
 * - bsp_watchdog.h
 * - stdint.h
 * - stm32h7xx_hal.h
 * - FreeRTOS.h, task.h
 * - debug.h, elog.h, iwdg.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Monitor CM7 and CM4 progress using the CubeMX IWDG1 handle.
 *
 * Processing flow:
 *
 * Track the CM7 default task and the CM4 counter on the CM7 time base.
 * The watchdog task controls the refresh schedule and trial confirmation.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! The kernel tick is one millisecond.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "bsp_watchdog.h"         /* Module header                            */

#include <stdint.h>               /* C standard library                       */

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"

#include "debug.h"                /* Middleware                               */
#if DEBUG_LOG_ENABLE
#define LOG_TAG "WDG"             /* EasyLogger module tag.                   */
#include "elog.h"
#endif  /* DEBUG_LOG_ENABLE */

#include "iwdg.h"                 /* CubeMX IWDG1 handle                      */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

_Static_assert(1000U == configTICK_RATE_HZ, "Watchdog requires a 1 ms tick");

#define WDG_DEFAULT_TIMEOUT_MS (8000U)  /* Default task heartbeat limit.     */

#define WDG_CM4_TIMEOUT_MS (8000U)  /* Maximum gap between CM4 updates.      */

typedef struct watchdog_heartbeat
{
    uint32_t last_kick_ms;   /* Actual tick, including during startup grace.  */
    uint8_t       started;   /* Set after the first heartbeat.                */
} watchdog_heartbeat_t;  /* Heartbeat progress */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static watchdog_heartbeat_t sg_heartbeat = {0};
static watchdog_heartbeat_t sg_cm4_progress = {0};
static uint32_t sg_cm4_counter = 0U;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Log the CM7 reset cause and clear the shared RCC reset flags.
 *
 * @return None.
 *
 * @note Other readers must sample RSR before this call.
 */
void Watchdog_LogResetCause(void)
{
#if DEBUG_LOG_ENABLE
    const uint32_t flags = RCC->RSR;

    /* Prioritize watchdog flags when multiple reset sources are set. */
    if (0U != (flags & RCC_RSR_IWDG1RSTF))
    {
        log_w("Reset cause: IWDG1");
    }
    else if (0U != (flags & RCC_RSR_WWDG1RSTF))
    {
        log_w("Reset cause: WWDG1");
    }
    else if (0U != (flags & RCC_RSR_PORRSTF))
    {
        log_i("Reset cause: POR/PDR");
    }
    else if (0U != (flags & RCC_RSR_PINRSTF))
    {
        log_i("Reset cause: NRST pin");
    }
    else if (0U != (flags & RCC_RSR_SFT1RSTF))
    {
        log_i("Reset cause: CM7 software reset");
    }
    else if (0U != (flags & RCC_RSR_SFT2RSTF))
    {
        log_i("Reset cause: CM4 software reset");
    }
    else
    {
        log_i("Reset cause: other (RSR=0x%08lX)", (unsigned long)flags);
    }
#endif  /* DEBUG_LOG_ENABLE */

    __HAL_RCC_CLEAR_RESET_FLAGS();
}

/**
 * @brief Record default task progress without refreshing IWDG1.
 *
 * @return None.
 *
 * @note Call only from the default task.
 */
void Watchdog_Kick(void)
{
    taskENTER_CRITICAL();
#if DEBUG_LOG_ENABLE
    const uint8_t first = (0U == sg_heartbeat.started);
#endif  /* DEBUG_LOG_ENABLE */
    sg_heartbeat.last_kick_ms = xTaskGetTickCount();
    sg_heartbeat.started      = 1U;
    taskEXIT_CRITICAL();

#if DEBUG_LOG_ENABLE
    if (0U != first)
    {
        log_i("First heartbeat: default");
    }
#endif  /* DEBUG_LOG_ENABLE */
}

/**
 * @brief Copy the default task heartbeat before checking it.
 *
 * @return watchdog_heartbeat_t : One consistent sample.
 */
static watchdog_heartbeat_t Watchdog_Snapshot(void)
{
    taskENTER_CRITICAL();
    const watchdog_heartbeat_t sample = sg_heartbeat;
    taskEXIT_CRITICAL();

    return sample;
}

/**
 * @brief Check the latest default task heartbeat.
 *
 * @retval BSP_WDG_HEALTHY The default task reported progress within the limit.
 * @retval BSP_WDG_STALLED The heartbeat is missing or overdue.
 *
 * @note Call from task context after the startup grace period.
 */
watchdog_health_t Watchdog_CheckHealth(void)
{
    const watchdog_heartbeat_t sample = Watchdog_Snapshot();
    const uint32_t age_ms = xTaskGetTickCount() - sample.last_kick_ms;

    if ((0U == sample.started) || (age_ms > WDG_DEFAULT_TIMEOUT_MS))
    {
#if DEBUG_LOG_ENABLE
        if (0U == sample.started)
        {
            log_e("Default heartbeat missing. IWDG1 refresh skipped.");
        }
        else
        {
            log_e("Default heartbeat stale: age=%lu ms, limit=%lu ms. "
                  "IWDG1 refresh skipped.", (unsigned long)age_ms,
                  (unsigned long)WDG_DEFAULT_TIMEOUT_MS);
        }
#endif  /* DEBUG_LOG_ENABLE */
        return BSP_WDG_STALLED;
    }

    return BSP_WDG_HEALTHY;
}

/** Only the watchdog task owns the CM4 baseline. */
void Watchdog_ResetCM4Heartbeat(const uint32_t counter)
{
    sg_cm4_counter = counter;
    sg_cm4_progress.last_kick_ms = xTaskGetTickCount();
    sg_cm4_progress.started = 1U;
}

/**
 * @brief Track changes in the CM4 counter using only the CM7 tick.
 *
 * @param[in] counter : Latest sample of the shared heartbeat word.
 *
 * @retval BSP_WDG_HEALTHY First sample or progress within the time limit.
 * @retval BSP_WDG_STALLED No change for more than eight seconds.
 *
 * @note Only the watchdog task calls this after CM4 boot confirmation.
 */
watchdog_health_t Watchdog_CheckCM4Heartbeat(const uint32_t counter)
{
    /* A zero first sample starts the deadline even if CM4 never publishes. */
    if ((0U == sg_cm4_progress.started) || (counter != sg_cm4_counter))
    {
        Watchdog_ResetCM4Heartbeat(counter);
    }

    const uint32_t age_ms = xTaskGetTickCount() - sg_cm4_progress.last_kick_ms;
    if (age_ms > WDG_CM4_TIMEOUT_MS)
    {
#if DEBUG_LOG_ENABLE
        log_e("CM4 heartbeat timeout: age=%lu ms, count=%lu. Stopping IWDG1 "
              "refresh.", (unsigned long)age_ms, (unsigned long)counter);
#endif  /* DEBUG_LOG_ENABLE */
        return BSP_WDG_STALLED;
    }
    return BSP_WDG_HEALTHY;
}

/**
 * @brief Reload the CM7 independent watchdog counter.
 *
 * @retval BSP_WDG_OK            IWDG1 was refreshed.
 * @retval BSP_WDG_ERROR_REFRESH HAL could not refresh IWDG1.
 *
 * @note Only the watchdog task may call this function.
 */
watchdog_status_t Watchdog_Refresh(void)
{
    const HAL_StatusTypeDef status = HAL_IWDG_Refresh(&hiwdg1);
    return (HAL_OK == status) ? BSP_WDG_OK : BSP_WDG_ERROR_REFRESH;
}

/**************************** Function Definitions ****************************/
