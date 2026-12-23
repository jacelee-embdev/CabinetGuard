/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file tim.h
 *
 * @par dependencies
 * - main.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM7 timer used by both SystemView recorders.
 *
 * Processing flow:
 *
 * Configure TIM2 once on CM7 and start it before releasing HSEM1.
 *
 * @version v1.0 2026-12-23
 *
 * @note 1 tab == 4 spaces! CM4 reads the counter without reconfiguring it.
 *
 ******************************************************************************/

#ifndef __TIM_H__
#define __TIM_H__

/********************************** Includes **********************************/

#include "main.h"                 /* MCU SDK / HAL                            */

/********************************** Includes **********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

extern TIM_HandleTypeDef htim2;

/**
 * @brief Configure TIM2 for free-running 32-bit timestamps.
 * @note Call after SystemClock_Config. A HAL failure enters Error_Handler.
 */
void MX_TIM2_Init(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __TIM_H__ */
