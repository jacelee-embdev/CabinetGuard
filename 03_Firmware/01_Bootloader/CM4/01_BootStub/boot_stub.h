/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file boot_stub.h
 *
 * @par dependencies
 * - None.
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Define the SRAM4 handoff between the CM7 app and the CM4 boot stub.
 *
 * Processing flow:
 *
 * CM7 clears the status, writes the slot base, then publishes the magic
 * word before starting CM4. CM4 consumes the request once and reports its
 * progress. The CM4 application reports successful startup separately.
 *
 * @version v0.8.6 2026-12-29
 *
 * @note 1 tab == 4 spaces! Use non-cacheable shared memory on CM7.
 *
 ******************************************************************************/

#ifndef __BOOT_STUB_H__
#define __BOOT_STUB_H__

/********************************** Defines ***********************************/

#define BOOT_STUB_MAGIC_ADDR  (0x3800F010U)  /* Request tag from CM7.         */
#define BOOT_STUB_BASE_ADDR   (0x3800F014U)  /* CM4 vector table address.     */
#define BOOT_STUB_STATUS_ADDR (0x3800F024U)  /* CM4 progress or error.        */
#define BOOT_STUB_MAGIC       (0x4A344D43U)  /* Valid request tag.            */

/* The status word holds one signed 32-bit value. */
typedef enum boot_stub_status
{
    BOOT_STUB_IDLE          =  0,  /* CM7 cleared the previous result.        */
    BOOT_STUB_READY         =  1,  /* CM4 entered the stub.                   */
    BOOT_STUB_JUMPING       =  2,  /* About to enter the application.         */
    BOOT_STUB_INVALID_PARAM = -1,  /* Invalid request tag or slot base.       */
    BOOT_STUB_INVALID_MSP   = -2,  /* Unexpected initial stack pointer.       */
    BOOT_STUB_INVALID_RESET = -3,  /* Invalid Thumb entry or range.           */
    BOOT_STUB_INVALID_STATE = -4,  /* Invalid CPU execution context.          */
} boot_stub_status_t;  /* CM4 boot stub status */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Start the CM4 application selected by CM7.
 *
 * @return None. Branch to the app or report an error and wait for reset.
 *
 * @note Call once from privileged Thread mode on MSP before HAL setup.
 *       The application must unmask interrupts before using them.
 */
void BootStub_Run(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BOOT_STUB_H__ */
