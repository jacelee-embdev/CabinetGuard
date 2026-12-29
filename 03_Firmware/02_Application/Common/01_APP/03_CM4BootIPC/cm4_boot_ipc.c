/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file cm4_boot_ipc.c
 *
 * @par dependencies
 * - cm4_boot_ipc.h
 * - stddef.h, stdint.h
 * - stm32h7xx.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Transfer CM4 startup data through the reserved SRAM4 control words.
 *
 * Processing flow:
 *
 * Publish the payload before its tag. Read the tag before the payload.
 * CM7 invalidates old replies while CM4 is held and clears consumed tags.
 *
 * @version v0.8.6 2026-12-29
 *
 * @note 1 tab == 4 spaces! One producer and one consumer per direction.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "cm4_boot_ipc.h"         /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

#include "stm32h7xx.h"            /* MCU SDK / HAL                            */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define CM4_BOOT_IPC_ALIVE_ADDR (0x3800F008U)  /* Reply tag.                  */
#define CM4_BOOT_IPC_SLOT_ADDR  (0x3800F00CU)  /* Linked slot index.          */
#define CM4_BOOT_IPC_ALIVE_TAG  (0x414C5645U)  /* CM4 self-test passed.       */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static volatile uint32_t * const sg_p_alive =
    (volatile uint32_t *)CM4_BOOT_IPC_ALIVE_ADDR;
static volatile uint32_t * const sg_p_slot =
    (volatile uint32_t *)CM4_BOOT_IPC_SLOT_ADDR;

#if defined(CORE_CM7)
static volatile int32_t * const sg_p_status =
    (volatile int32_t *)BOOT_STUB_STATUS_ADDR;
#endif  /* CORE_CM7 */

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

#if defined(CORE_CM7)
/**
 * @brief Initialize one boot exchange before CM7 enables CM4.
 * @param[in] slot : Selected application slot.
 * @return cm4_boot_ipc_status_t : Success or invalid slot.
 */
cm4_boot_ipc_status_t CM4BootIPC_PostRequest(const flash_slot_t slot)
{
    /********** 1. Resolve the CM4 vector table ***********/
    const flash_partition_t * const p_info =
        FlashPartition_GetInfo(FLASH_CORE_CM4, slot);
    if (NULL == p_info)
    {
        return CM4_BOOT_IPC_ERROR_SLOT;
    }

    /** 2. Discard retained data from the previous boot ***/
    volatile uint32_t * const p_magic =
        (volatile uint32_t *)BOOT_STUB_MAGIC_ADDR;
    volatile uint32_t * const p_base =
        (volatile uint32_t *)BOOT_STUB_BASE_ADDR;

    *p_magic     =                 0U;
    *sg_p_alive  =                 0U;
    *sg_p_slot   = FLASH_SLOT_INVALID;
    *sg_p_status =     BOOT_STUB_IDLE;
    __DMB();

    /*** 3. Publish the address before the request tag ****/
    *p_base = p_info->base;
    __DMB();
    *p_magic = BOOT_STUB_MAGIC;
    __DSB();

    return CM4_BOOT_IPC_OK;
}

/**
 * @brief Decode the signed 32-bit status written by BootStub_Run.
 * @return boot_stub_status_t : Known progress or fault code.
 */
boot_stub_status_t CM4BootIPC_ReadStubStatus(void)
{
    const int32_t status = *sg_p_status;
    __DMB();

    switch (status)
    {
        case BOOT_STUB_IDLE:
        case BOOT_STUB_READY:
        case BOOT_STUB_JUMPING:
        case BOOT_STUB_INVALID_PARAM:
        case BOOT_STUB_INVALID_MSP:
        case BOOT_STUB_INVALID_RESET:
        case BOOT_STUB_INVALID_STATE:
            return (boot_stub_status_t)status;

        default:
            return BOOT_STUB_INVALID_STATE;
    }
}

/**
 * @brief Accept only an explicitly tagged, full-width CM4 slot number.
 * @param[out] p_slot : Validated slot or FLASH_SLOT_INVALID.
 * @return cm4_boot_ipc_status_t : Pending, received or malformed reply.
 */
cm4_boot_ipc_status_t CM4BootIPC_TakeAlive(flash_slot_t * const p_slot)
{
    /******* 1. Check the output and the reply tag ********/
    if (NULL == p_slot)
    {
        return CM4_BOOT_IPC_ERROR_PARAM;
    }
    *p_slot = FLASH_SLOT_INVALID;

    const uint32_t tag = *sg_p_alive;
    if (0U == tag)
    {
        return CM4_BOOT_IPC_PENDING;
    }
    if (CM4_BOOT_IPC_ALIVE_TAG != tag)
    {
        return CM4_BOOT_IPC_ERROR_TAG;
    }

    /** 2. Snapshot the payload before clearing the tag ***/
    __DMB();
    const uint32_t slot = *sg_p_slot;
    __DMB();
    *sg_p_alive = 0U;
    __DSB();

    if ((FLASH_SLOT_A != slot) && (FLASH_SLOT_B != slot))
    {
        return CM4_BOOT_IPC_ERROR_SLOT;
    }

    *p_slot = (flash_slot_t)slot;
    return CM4_BOOT_IPC_OK;
}

#else
/**
 * @brief Report the linked CM4 image independently of the requested slot.
 * @return cm4_boot_ipc_status_t : Success or an unexpected vector base.
 */
cm4_boot_ipc_status_t CM4BootIPC_ReportAlive(void)
{
    const flash_slot_t slot = FlashPartition_RunningSlot();
    if ((FLASH_SLOT_A != slot) && (FLASH_SLOT_B != slot))
    {
        return CM4_BOOT_IPC_ERROR_SLOT;
    }

    *sg_p_slot = (uint32_t)slot;
    __DMB();
    *sg_p_alive = CM4_BOOT_IPC_ALIVE_TAG;
    __DSB();

    return CM4_BOOT_IPC_OK;
}
#endif  /* CORE_CM7 */

/**************************** Function Definitions ****************************/
