/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_mpu.h
 *
 * @par dependencies
 * - No external headers required.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM7 MPU configuration for the shared RTT region.
 *
 * Processing flow:
 *
 * Apply the board region after the generated MPU setup and before RTT startup.
 *
 * @version v1.0 2026-12-23
 *
 * @note 1 tab == 4 spaces! Configure the region before enabling D-Cache.
 *
 ******************************************************************************/

#ifndef __BSP_MPU_H__
#define __BSP_MPU_H__

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Configure CM7 MPU region 1 for the shared RTT control block and data.
 * @note Call once after MPU_Config and before enabling D-Cache or waking CM4.
 */
void MPU_ConfigRttRegion(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BSP_MPU_H__ */
