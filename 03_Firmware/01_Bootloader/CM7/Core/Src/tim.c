/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file tim.c
 *
 * @par dependencies
 * - tim.h
 * - stddef.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Configure the shared TIM2 time base on CM7.
 *
 * Processing flow:
 *
 * Divide the 240 MHz timer clock by 24. Use the internal clock without
 * update interrupts. The caller starts the timer after configuration.
 *
 * @version v1.0 2026-12-23
 *
 * @note 1 tab == 4 spaces! Match the TIM2 settings in STM32H757XIH6.ioc.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "tim.h"                  /* Module header                            */

#include <stddef.h>               /* C standard library                       */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

/* Keep the exported handle and MX entry point compatible with CubeMX. */
TIM_HandleTypeDef htim2 = {0};

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Configure the internal TIM2 clock and full 32-bit counting range.
 * @note A HAL setup failure stops startup before CM4 accesses the timer.
 */
void MX_TIM2_Init(void)
{
    TIM_ClockConfigTypeDef clock_config = {0};

    htim2.Instance               =                          TIM2;
    htim2.Init.Prescaler         =                           23U;
    htim2.Init.CounterMode       =            TIM_COUNTERMODE_UP;
    htim2.Init.Period            =                   0xFFFFFFFFU;
    htim2.Init.ClockDivision     =        TIM_CLOCKDIVISION_DIV1;
    htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_OK != HAL_TIM_Base_Init(&htim2))
    {
        Error_Handler();
    }

    clock_config.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
    if (HAL_OK != HAL_TIM_ConfigClockSource(&htim2, &clock_config))
    {
        Error_Handler();
    }
}

/**
 * @brief Request the TIM2 peripheral clock for CM7.
 * @param[in] p_timer : HAL timer handle. Ignore unrelated instances.
 */
void HAL_TIM_Base_MspInit(TIM_HandleTypeDef * const p_timer)
{
    if ((NULL != p_timer) && (TIM2 == p_timer->Instance))
    {
        __HAL_RCC_TIM2_CLK_ENABLE();
    }
}

/**************************** Function Definitions ****************************/
