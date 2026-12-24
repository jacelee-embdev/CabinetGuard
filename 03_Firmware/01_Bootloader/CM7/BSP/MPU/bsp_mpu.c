/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_mpu.c
 *
 * @par dependencies
 * - bsp_mpu.h
 * - stm32h7xx_hal.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Configure non-cacheable SRAM4 for CM7, CM4 and J-Link RTT access.
 *
 * Processing flow:
 *
 * Keep the generated region 0 and apply the shared memory attributes to
 * region 1 before the first access to the RTT control block.
 *
 * @version v1.0 2026-12-23
 *
 * @note 1 tab == 4 spaces! Cover all four SRAM4 slots in both images.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "bsp_mpu.h"              /* Module header                            */

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define MPU_RTT_BASE_ADDRESS (0x38000000U)  /* First 32 KiB of SRAM4.         */

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Map the RTT region as shareable, non-cacheable normal memory.
 * @note Preserve region 0 and the privileged default memory map.
 */
void MPU_ConfigRttRegion(void)
{
    MPU_Region_InitTypeDef region = {0};

    region.Enable           = MPU_REGION_ENABLE;
    region.Number           = MPU_REGION_NUMBER1;
    region.BaseAddress      = MPU_RTT_BASE_ADDRESS;
    region.Size             = MPU_REGION_SIZE_32KB;
    region.SubRegionDisable = 0U;
    region.TypeExtField     = MPU_TEX_LEVEL1;
    region.AccessPermission = MPU_REGION_FULL_ACCESS;
    region.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    region.IsShareable      = MPU_ACCESS_SHAREABLE;
    region.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
    region.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_Disable();
    HAL_MPU_ConfigRegion(&region);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

/**************************** Function Definitions ****************************/
