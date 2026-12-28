/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_watchdog.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief CM7 default task heartbeat and IWDG1 supervision.
 *
 * Processing flow:
 *
 * Initialize IWDG1 and the RTOS kernel before starting the monitor.
 * The default task reports progress. Only the watchdog task refreshes
 * the hardware counter.
 *
 * @version v0.8.5 2026-12-28
 *
 * @note 1 tab == 4 spaces! Normal operation requires the default task.
 *
 ******************************************************************************/

#ifndef __BSP_WATCHDOG_H__
#define __BSP_WATCHDOG_H__

/********************************** Defines ***********************************/

typedef enum watchdog_status
{
    BSP_WDG_OK            =  0,  /* IWDG1 was refreshed.                      */
    BSP_WDG_ERROR_REFRESH = -1,  /* The hardware refresh failed.              */
} watchdog_status_t;  /* Hardware refresh result */

typedef enum watchdog_health
{
    BSP_WDG_STALLED = 0,  /* Do not refresh or confirm a trial.               */
    BSP_WDG_HEALTHY,      /* The default task is healthy.                     */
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
