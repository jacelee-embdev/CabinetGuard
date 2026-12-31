/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_watchdog.h
 *
 * @par dependencies
 * - stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Dual-core heartbeat monitoring and IWDG1 supervision.
 *
 * Processing flow:
 *
 * Initialize IWDG1 and the RTOS kernel before starting the monitor.
 * Check the CM7 task heartbeat and the CM4 progress counter separately.
 * Only the CM7 watchdog task refreshes the hardware counter.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! Normal operation requires the default task.
 *
 ******************************************************************************/

#ifndef __BSP_WATCHDOG_H__
#define __BSP_WATCHDOG_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef enum watchdog_status
{
    BSP_WDG_OK            =  0,  /* IWDG1 was refreshed.                      */
    BSP_WDG_ERROR_REFRESH = -1,  /* The hardware refresh failed.              */
} watchdog_status_t;  /* Hardware refresh result */

typedef enum watchdog_health
{
    BSP_WDG_STALLED = 0,  /* Do not refresh or confirm a trial.               */
    BSP_WDG_HEALTHY,      /* The sample is within limits.                     */
} watchdog_health_t;  /* Current supervision result */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Log the CM7 reset cause and clear the shared RCC reset flags.
 *
 * @return None.
 *
 * @note Call once after logger setup and after all readers have sampled RSR.
 *       The flags are cleared even when diagnostic logging is disabled.
 */
void Watchdog_LogResetCause(void);

/**
 * @brief Check the latest default task heartbeat.
 *
 * @retval BSP_WDG_HEALTHY The default task reported progress within the limit.
 * @retval BSP_WDG_STALLED The heartbeat is missing or overdue.
 *
 * @note Call from task context after the startup grace period.
 */
watchdog_health_t Watchdog_CheckHealth(void);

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
watchdog_health_t Watchdog_CheckCM4Heartbeat(uint32_t counter);

/**
 * @brief Restart the CM4 deadline from a verified post-release heartbeat.
 * @param[in] counter : Fresh CM4 sample observed by the watchdog task.
 * @note Does not refresh IWDG1 or change CM7 supervision.
 */
void Watchdog_ResetCM4Heartbeat(uint32_t counter);

/**
 * @brief Reload the CM7 independent watchdog counter.
 *
 * @retval BSP_WDG_OK            IWDG1 was refreshed.
 * @retval BSP_WDG_ERROR_REFRESH HAL could not refresh IWDG1.
 *
 * @note Only the watchdog task may call this function.
 */
watchdog_status_t Watchdog_Refresh(void);

/**
 * @brief Record default task progress without refreshing IWDG1.
 *
 * @return None.
 *
 * @note Call only from the default task.
 */
void Watchdog_Kick(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BSP_WATCHDOG_H__ */
