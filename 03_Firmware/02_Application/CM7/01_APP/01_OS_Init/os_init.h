/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file os_init.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM7 business initialization entry point.
 *
 * Processing flow:
 *
 * Start the kernel only after all required tasks have been created.
 *
 * @version v0.8.5 2026-12-28
 *
 * @note 1 tab == 4 spaces! CubeMX owns the default task.
 *
 ******************************************************************************/

#ifndef __OS_INIT_H__
#define __OS_INIT_H__

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Create CM7 business tasks before the scheduler starts.
 *
 * @return None.
 *
 * @note Call from MX_FREERTOS_Init after osKernelInitialize. Creation
 *       failure enters Error_Handler and leaves IWDG1 running.
 */
void OS_Init(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __OS_INIT_H__ */
