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
 * @brief Configure non-cacheable SRAM4 for RTT and CM4 boot messages.
 *
 * Processing flow:
 *
 * Keep the generated region 0. Map RTT in region 1 and boot IPC in region 2
 * before accessing either shared area.
 *
 * @version v1.0 2026-12-23
 *
 * @note 1 tab == 4 spaces! The boot IPC region is independent of RTT.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "bsp_mpu.h"              /* Module header                            */

#include <stdint.h>               /* C standard library                       */

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define MPU_RTT_BASE_ADDRESS      (0x38000000U)  /* First 32 KiB of SRAM4.    */
#define MPU_BOOT_IPC_BASE_ADDRESS (0x3800F000U)  /* Last 4 KiB of SRAM4.      */

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Map shared SRAM4 as non-cacheable normal memory.
 * @param[in] number : MPU region number.
 * @param[in] base   : Aligned SRAM4 base address.
 * @param[in] size   : HAL region size encoding.
 */
static void MPU_ConfigSharedRegion(const uint8_t number, const uint32_t base,
                                   const uint8_t size)
{
    MPU_Region_InitTypeDef region = {0};

    region.Enable           = MPU_REGION_ENABLE;
    region.Number           = number;
    region.BaseAddress      = base;
    region.Size             = size;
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

/**
 * @brief Map the shared RTT and SystemView buffers in MPU region 1.
 */
void MPU_ConfigRttRegion(void)
{
    MPU_ConfigSharedRegion(MPU_REGION_NUMBER1, MPU_RTT_BASE_ADDRESS,
                           MPU_REGION_SIZE_32KB);
}

/**
 * @brief Map the CM4 boot request and reply in MPU region 2.
 */
void MPU_ConfigBootIpcRegion(void)
{
    MPU_ConfigSharedRegion(MPU_REGION_NUMBER2, MPU_BOOT_IPC_BASE_ADDRESS,
                           MPU_REGION_SIZE_4KB);
}

/**************************** Function Definitions ****************************/
