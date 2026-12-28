/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bootloader.h
 *
 * @par dependencies
 * - stdint.h
 * - flash_partition_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Declare the CM7 A/B boot flow and handoff interfaces.
 *
 * Processing flow:
 *
 * Call Bootloader_Run once after the hardware and boot record store are
 * ready. It selects the CM7 image and transfers control to its reset handler.
 * On failure, Error_Handler waits for IWDG1 to reset the device.
 *
 * @version v0.8.5 2026-12-28
 *
 * @note 1 tab == 4 spaces! The app must unmask interrupts before HAL timeouts.
 *
 ******************************************************************************/

#ifndef BOOTLOADER_H
#define BOOTLOADER_H

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */
#include "flash_partition_mgr.h"  /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef enum boot_status
{
    BOOT_OK            =  0,  /* Both vector words passed the checks.         */
    BOOT_ERROR_MSP     = -1,  /* Unexpected initial stack pointer.            */
    BOOT_ERROR_RESET   = -2,  /* Invalid Thumb entry or address.              */
    BOOT_ERROR_CONTEXT = -3,  /* Invalid execution mode or stack.             */
    BOOT_ERROR_SLOT    = -4,  /* Invalid application slot.                    */
} boot_status_t;  /* CM7 boot status */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Select and start the CM7 application from the EEPROM boot record.
 *
 * @return None. Control passes to the application or to Error_Handler.
 *
 * @note Call once in privileged Thread mode on MSP after IWDG1, EEPROM,
 *       boot record access and optional logging have been initialized.
 */
void Bootloader_Run(void);

/**
 * @brief Check the selected slot vectors without changing hardware state.
 * @param[in] slot  : Target CM7 application slot (A or B).
 * @param[in] msp   : First word of the vector table.
 * @param[in] reset : Raw reset vector including the Thumb bit.
 * @retval BOOT_OK          Both vector words match the selected slot layout.
 * @retval BOOT_ERROR_SLOT  Invalid application slot.
 * @retval BOOT_ERROR_MSP   Initial MSP differs from the CM7 stack top.
 * @retval BOOT_ERROR_RESET Invalid Thumb bit or entry outside the selected slot.
 * @note These checks do not verify the rest of the firmware image.
 */
boot_status_t Bootloader_CheckVectors(flash_slot_t slot,
                                      uint32_t msp,
                                      uint32_t reset);

/**
 * @brief Validate and start the selected CM7 app from privileged thread mode on MSP.
 * @param[in] slot  : Target CM7 application slot (A or B).
 * @retval BOOT_ERROR_CONTEXT Caller is in an exception, unprivileged or on PSP.
 * @retval BOOT_ERROR_SLOT    Invalid application slot.
 * @retval BOOT_ERROR_MSP     Invalid initial stack pointer.
 * @retval BOOT_ERROR_RESET   Invalid reset vector.
 * @note Returns only on failure, before any hardware changes. On success,
 *       the app takes over with PRIMASK set and SysTick stopped.
 */
boot_status_t Bootloader_JumpToApp(flash_slot_t slot);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* BOOTLOADER_H */
