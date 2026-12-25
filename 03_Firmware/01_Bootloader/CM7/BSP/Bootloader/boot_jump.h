/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file boot_jump.h
 *
 * @par dependencies
 * - stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM7 App A vector check and boot entry point.
 *
 * Processing flow:
 *
 * Call Bootloader_JumpToApp from main after the last boot log.
 * Handle any returned error in the bootloader. A valid jump never returns.
 *
 * @version v0.8.2 2026-12-25
 *
 * @note 1 tab == 4 spaces! App A must unmask interrupts before HAL timeouts.
 *
 ******************************************************************************/

#ifndef __BOOT_JUMP_H__
#define __BOOT_JUMP_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef enum boot_status
{
    BOOT_OK            =  0,  /* Both vector words passed the checks.         */
    BOOT_ERROR_MSP     = -1,  /* Unexpected initial stack pointer.            */
    BOOT_ERROR_RESET   = -2,  /* Invalid Thumb entry or address.              */
    BOOT_ERROR_CONTEXT = -3,  /* Invalid execution mode or stack.             */
} boot_status_t;  /* CM7 boot status */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Check the App A vector words without changing hardware state.
 * @param[in] msp   : First word of the vector table.
 * @param[in] reset : Raw reset vector including the Thumb bit.
 * @retval BOOT_OK          Both vector words match the App A layout.
 * @retval BOOT_ERROR_MSP   Initial MSP differs from the App A stack top.
 * @retval BOOT_ERROR_RESET Invalid Thumb bit or entry outside App A code.
 * @note These checks do not verify the rest of the firmware image.
 */
boot_status_t Bootloader_CheckVectors(uint32_t msp, uint32_t reset);

/**
 * @brief Validate and start CM7 App A from privileged thread mode on MSP.
 * @retval BOOT_ERROR_CONTEXT Caller is in an exception, unprivileged or on PSP.
 * @retval BOOT_ERROR_MSP     Invalid initial stack pointer.
 * @retval BOOT_ERROR_RESET   Invalid reset vector.
 * @note Returns only on failure, before any hardware changes. On success,
 *       App A takes over with PRIMASK set and SysTick stopped.
 */
boot_status_t Bootloader_JumpToApp(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BOOT_JUMP_H__ */
