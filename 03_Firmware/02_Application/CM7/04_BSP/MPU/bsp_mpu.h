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
 * @brief Declare the CM7 MPU configuration for RTT and CM4 boot IPC.
 *
 * Processing flow:
 *
 * Apply the shared regions after the generated MPU setup.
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

/**
 * @brief Configure CM7 MPU region 2 for CM4 boot requests and replies.
 * @note Call after MPU_Config even when RTT is disabled.
 */
void MPU_ConfigBootIpcRegion(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BSP_MPU_H__ */
