/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file firmware_writer.c
 *
 * @par dependencies
 * - firmware_writer.h
 * - stddef.h, stdint.h, string.h
 * - stm32h7xx.h
 * - crc.h
 * - bsp_flash.h, flash_layout.h, eeprom_partition_mgr.h, ota_coordinator.h
 * - FreeRTOS.h, task.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Stage and verify an inactive application image from CM7.
 *
 * Processing flow:
 *
 * Keep the first Flash word in RAM so interrupted transfers have no reset
 * vector. Combine fragments into whole words and let the BSP pad the tail.
 * Check the staged prefix and the Flash body as one CRC stream, then use
 * the BSP's verified write to commit the exact prefix used in the CRC.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! A committed image still needs boot selection.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "firmware_writer.h"      /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <string.h>

#include "stm32h7xx.h"            /* MCU SDK / HAL                            */

#include "FreeRTOS.h"
#include "task.h"
#include "crc.h"                  /* Middleware                               */

#include "bsp_flash.h"            /* User modules                             */
#include "flash_layout.h"
#include "eeprom_partition_mgr.h"
#include "ota_coordinator.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#if !defined(CORE_CM7) || defined(CORE_CM4)
#error "Firmware writer requires the CM7 application"
#endif  /* CORE_CM7 */

/* Account for the core exceptions and every external interrupt. */
#define WRITER_VECTOR_BYTES ((16U + WAKEUP_PIN_IRQn + 1U) * sizeof(uint32_t))
#define WRITER_READ_BYTES   (128U)        /* CRC readback block.              */

_Static_assert(FLASH_PARTITION_SECTOR_BYTES == BSP_FLASH_SECTOR_BYTES,
               "Flash and partition sector sizes must match");
_Static_assert(0U == (FLASH_PARTITION_SLOT_BYTES % BSP_FLASH_WORD_BYTES),
               "Final word padding must fit in the slot");

typedef enum writer_stage
{
    WRITER_IDLE = 0,  /* No target selected.                                  */
    WRITER_PREPARED,  /* Layout checked, awaiting permission to erase.        */
    WRITER_ERASED,    /* Erase verified, awaiting the expected CRC.           */
    WRITER_WRITING,   /* Accept fragments or finish a complete image.         */
} writer_stage_t;  /* Single owner, no hardware operations in parallel */

typedef struct firmware_session
{
    writer_stage_t                                   stage; /* Write phase.   */
    TaskHandle_t                                     owner; /* CM7 caller.    */
    uint32_t                                       hold_id; /* CM4 hold only. */
    flash_slot_t                                   running; /* Peer or local. */
    const flash_partition_t *                       p_slot; /* NULL if idle.  */
    firmware_image_t                                 image; /* Target image.  */
    uint32_t                                      received; /* Bytes taken.   */
    uint32_t head[BSP_FLASH_WORD_BYTES / sizeof(uint32_t)]; /* Boot vectors.  */
    uint8_t                     word[BSP_FLASH_WORD_BYTES]; /* Partial word.  */
} firmware_session_t;  /* Owned by one CM7 task */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static firmware_session_t sg_writer = {0};

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/** An old Bank 2 transfer must not continue under a later hold. */
static bool FirmwareWriter_Access(void)
{
    return (FLASH_CORE_CM7 == sg_writer.image.core) ||
           ((0U != sg_writer.hold_id) &&
            (sg_writer.hold_id ==
             OTACoordinator_CM4Access(sg_writer.image.slot)));
}

/** The network and RTT tasks can reach the same non-reentrant writer. */
static firmware_writer_status_t FirmwareWriter_Check(const writer_stage_t stage)
{
    taskENTER_CRITICAL();
    const bool owns = (sg_writer.owner == xTaskGetCurrentTaskHandle()) &&
                      (stage == sg_writer.stage);
    taskEXIT_CRITICAL();
    if (!owns)
    {
        return FIRMWARE_WRITER_ERROR_STATE;
    }
    if (!FirmwareWriter_Access())
    {
        FirmwareWriter_Abort();
        return FIRMWARE_WRITER_ERROR_PROTECTED;
    }
    return FIRMWARE_WRITER_OK;
}

/**
 * @brief Close the current transfer without modifying Flash.
 *
 * @return None.
 *
 * @note Safe when idle. Staged bytes remain in RAM until overwritten.
 *       Restarting with Begin erases the destination again.
 */
void FirmwareWriter_Abort(void)
{
    taskENTER_CRITICAL();
    if (sg_writer.owner == xTaskGetCurrentTaskHandle())
    {
        sg_writer.stage    = WRITER_IDLE;
        sg_writer.owner    = NULL;
        sg_writer.p_slot   = NULL;
        sg_writer.hold_id  = 0U;
        sg_writer.received = 0U;
    }
    taskEXIT_CRITICAL();
}

/**
 * @brief Validate the target before invalidating old image metadata.
 * @param[in] p_image : Target core, slot and exact image size.
 * @param[in] running : Confirmed running slot on the target core.
 * @return Writer result. No EEPROM or Flash changes on this path.
 */
firmware_writer_status_t FirmwareWriter_Prepare(
                                    const firmware_image_t * const      p_image,
                                    const flash_slot_t                  running
                                                                               )
{
    /***** 1. Require an idle writer and valid input ******/
    if (NULL == p_image)
    {
        return FIRMWARE_WRITER_ERROR_ARGUMENT;
    }

    /******* 2. Check the descriptor and image size *******/
    const firmware_image_t image = *p_image;
    const flash_partition_t * const p_slot =
        FlashPartition_GetInfo(image.core, image.slot);
    if (NULL == p_slot)
    {
        return FIRMWARE_WRITER_ERROR_ARGUMENT;
    }
    /* Reserve the full vector table and one Thumb halfword. */
    if ((image.size_bytes < (WRITER_VECTOR_BYTES + sizeof(uint16_t))) ||
        (image.size_bytes > p_slot->size_bytes))
    {
        return FIRMWARE_WRITER_ERROR_SIZE;
    }

    /******** 3. Exclude active and unknown slots *********/
    /* Only the target core can confirm which of its slots is active. */
    const flash_slot_t local = FlashPartition_RunningSlot();
    if ((FLASH_SLOT_INVALID == local) ||
        ((FLASH_CORE_CM7 == image.core) && (local != running)) ||
        (image.slot != FlashPartition_InactiveSlot(running)))
    {
        return FIRMWARE_WRITER_ERROR_PROTECTED;
    }

    uint32_t hold_id = 0U;
    if (FLASH_CORE_CM4 == image.core)
    {
        hold_id = OTACoordinator_CM4Access(image.slot);
        if ((0U == hold_id) || (BSP_FLASH_BANK_2 != p_slot->bank))
        {
            return FIRMWARE_WRITER_ERROR_PROTECTED;
        }
    }

    taskENTER_CRITICAL();
    if (WRITER_IDLE != sg_writer.stage)
    {
        taskEXIT_CRITICAL();
        return FIRMWARE_WRITER_ERROR_STATE;
    }
    sg_writer.owner   = xTaskGetCurrentTaskHandle();
    sg_writer.hold_id = hold_id;
    sg_writer.running = running;
    sg_writer.image   = image;
    sg_writer.p_slot  = p_slot;
    sg_writer.stage   = WRITER_PREPARED;
    taskEXIT_CRITICAL();
    return FIRMWARE_WRITER_OK;
}

/**
 * @brief Check the hold and invalidate CM4 metadata before erasure.
 * @return Writer result. An erase error invalidates the prepared target.
 */
firmware_writer_status_t FirmwareWriter_Erase(void)
{
    const firmware_writer_status_t check = FirmwareWriter_Check(WRITER_PREPARED);
    if (FIRMWARE_WRITER_OK != check)
    {
        return check;
    }

    const flash_partition_t * const p_slot = sg_writer.p_slot;
    if (FLASH_CORE_CM4 == sg_writer.image.core)
    {
        const flash_slot_t target = sg_writer.image.slot;
        if (EEPROM_BOOT_RECORD_OK !=
            EEPROMBootRecord_ClearCM4SlotImage(sg_writer.running, target))
        {
            FirmwareWriter_Abort();
            return FIRMWARE_WRITER_ERROR_RECORD;
        }
    }
    /* Keep Bank 1's original single request. Recheck Bank 2 per sector. */
    uint32_t first = p_slot->first_sector;
    while (first <= p_slot->last_sector)
    {
        if (!FirmwareWriter_Access())
        {
            FirmwareWriter_Abort();
            return FIRMWARE_WRITER_ERROR_PROTECTED;
        }
        const uint32_t last = (FLASH_CORE_CM4 == sg_writer.image.core) ?
                              first : p_slot->last_sector;
        if (BSP_FLASH_OK != Flash_EraseSectors(p_slot->bank, first, last))
        {
            FirmwareWriter_Abort();
            return FIRMWARE_WRITER_ERROR_ERASE;
        }
        first = last + 1U;
    }

    sg_writer.stage = WRITER_ERASED;
    return FIRMWARE_WRITER_OK;
}

/**
 * @brief Bind the expected CRC before accepting the first byte.
 * @param[in] crc32 : CRC-32/ISO-HDLC from START_TRANSFER. Zero is valid.
 * @return Writer result. The CRC cannot change after this call succeeds.
 */
firmware_writer_status_t FirmwareWriter_Start(const uint32_t crc32)
{
    const firmware_writer_status_t check = FirmwareWriter_Check(WRITER_ERASED);
    if (FIRMWARE_WRITER_OK != check)
    {
        return check;
    }
    sg_writer.image.crc32 =          crc32;
    sg_writer.received    =             0U;
    sg_writer.stage       = WRITER_WRITING;
    return FIRMWARE_WRITER_OK;
}

/**
 * @brief Open a transfer by erasing the inactive application slot.
 *
 * @par Processing steps
 * 1. Check the image description and minimum vector and code space.
 * 2. Require a known local slot and the inactive target on the chosen core.
 * 3. Erase every target sector before accepting the first fragment.
 *
 * @param[in] p_image : Image description copied before erasure.
 * @param[in] running : Confirmed running slot reported by the target core.
 *
 * @return firmware_writer_status_t : Session creation result.
 * @retval FIRMWARE_WRITER_OK              The target is erased and ready for
 *                                         offset zero.
 * @retval FIRMWARE_WRITER_ERROR_STATE     A transfer is already open.
 * @retval FIRMWARE_WRITER_ERROR_ARGUMENT  Missing description or invalid
 *                                         target.
 * @retval FIRMWARE_WRITER_ERROR_SIZE      The image is too short or too large.
 * @retval FIRMWARE_WRITER_ERROR_PROTECTED The running or target slot is
 *                                         unsafe.
 * @retval FIRMWARE_WRITER_ERROR_ERASE     Erasure or verification failed.
 *
 * @note CM7 cross-checks its own linked slot. For CM4, the caller must obtain
 *       the peer slot and arrange safe Bank 2 access before calling. An erase
 *       failure may leave the slot partially erased.
 */
firmware_writer_status_t FirmwareWriter_Begin(
                                    const firmware_image_t * const      p_image,
                                    const flash_slot_t                  running
                                                                               )
{
    const firmware_writer_status_t status =
        FirmwareWriter_Prepare(p_image, running);
    if (FIRMWARE_WRITER_OK != status)
    {
        return status;
    }

    const firmware_writer_status_t erased = FirmwareWriter_Erase();
    return (FIRMWARE_WRITER_OK == erased) ?
           FirmwareWriter_Start(sg_writer.image.crc32) : erased;
}

/**
 * @brief Validate the buffered vectors against both slot and image limits.
 *
 * @return firmware_writer_status_t : Header validation result.
 * @retval FIRMWARE_WRITER_OK            The initial stack and reset entry are
 *                                       valid.
 * @retval FIRMWARE_WRITER_ERROR_VECTORS The stack or entry is invalid.
 *
 * @note Requires an open session and the first complete Flash word. The reset
 *       entry must leave room for at least one Thumb halfword.
 */
static firmware_writer_status_t FirmwareWriter_CheckVectors(void)
{
    /******** 1. Apply the partition vector checks ********/
    const uint32_t reset = sg_writer.head[1U];
    const flash_partition_status_t status = FlashPartition_CheckVectors(
        sg_writer.image.core, sg_writer.image.slot, sg_writer.head[0U], reset);

    /******* 2. Bound the entry to the actual image *******/
    /* An odd reset vector points one byte past the aligned entry. */
    if ((FLASH_PARTITION_OK != status) ||
        ((reset - sg_writer.p_slot->base) >= sg_writer.image.size_bytes))
    {
        return FIRMWARE_WRITER_ERROR_VECTORS;
    }
    return FIRMWARE_WRITER_OK;
}

/**
 * @brief Accept the next consecutive fragment of the current image.
 *
 * @par Processing steps
 * 1. Check the next offset before subtracting it from the image length.
 * 2. Accumulate fragments until a full word or the image end is reached.
 * 3. Keep the first word in RAM and program subsequent words once.
 *
 * @param[in] offset : Byte offset from the start of the image, initially zero.
 * @param[in] p_data : Stable RAM buffer valid for this call.
 * @param[in] length : Nonzero number of payload bytes in the fragment.
 *
 * @return firmware_writer_status_t : Fragment acceptance result.
 * @retval FIRMWARE_WRITER_OK             All bytes were accepted, including
 *                                        staged bytes.
 * @retval FIRMWARE_WRITER_ERROR_STATE    No transfer is open.
 * @retval FIRMWARE_WRITER_ERROR_ARGUMENT The source pointer is NULL.
 * @retval FIRMWARE_WRITER_ERROR_OFFSET   Bytes were skipped or repeated.
 * @retval FIRMWARE_WRITER_ERROR_SIZE     Empty fragment or too many bytes.
 * @retval FIRMWARE_WRITER_ERROR_VECTORS  The buffered vectors are invalid.
 * @retval FIRMWARE_WRITER_ERROR_WRITE    A payload write failed.
 *
 * @note Argument, offset and size errors leave progress unchanged. A vector or
 *       programming error closes the session. Begin again to retry.
 */
firmware_writer_status_t FirmwareWriter_Write(
                                    const uint32_t                       offset,
                                    const uint8_t * const                p_data,
                                    const uint32_t                       length
                                                                               )
{
    /********* 1. Validate the session and source *********/
    const firmware_writer_status_t check = FirmwareWriter_Check(WRITER_WRITING);
    if (FIRMWARE_WRITER_OK != check)
    {
        return check;
    }
    if (NULL == p_data)
    {
        return FIRMWARE_WRITER_ERROR_ARGUMENT;
    }

    /****** 2. Enforce order and remaining capacity *******/
    if (offset != sg_writer.received)
    {
        return FIRMWARE_WRITER_ERROR_OFFSET;
    }
    /* The accepted offset cannot exceed the declared image length. */
    if ((0U == length) || (length > (sg_writer.image.size_bytes - offset)))
    {
        return FIRMWARE_WRITER_ERROR_SIZE;
    }

    /******** 3. Assemble consecutive Flash words *********/
    uint32_t used = 0U;
    while (used < length)
    {
        /**** 3.1 Locate fragment *****/
        const uint32_t index = sg_writer.received % BSP_FLASH_WORD_BYTES;
        const uint32_t base  =                sg_writer.received - index;
        const uint32_t space =              BSP_FLASH_WORD_BYTES - index;
        const uint32_t left  =                             length - used;
        const uint32_t count =             (left < space) ? left : space;
        uint8_t * const p_word = (0U == base) ?
                                 (uint8_t *)sg_writer.head : sg_writer.word;

        /****** 3.2 Stage bytes *******/
        memcpy(&p_word[index], &p_data[used], count);
        sg_writer.received += count;
        used               += count;

        /* Carry a short word across packets unless this is the image tail. */
        if ((count < space) &&
            (sg_writer.received < sg_writer.image.size_bytes))
        {
            break;
        }

        if (0U == base)
        {
            /*** 3.3 Check vectors ****/
            const firmware_writer_status_t status =
                FirmwareWriter_CheckVectors();
            if (FIRMWARE_WRITER_OK != status)
            {
                FirmwareWriter_Abort();
                return status;
            }
        }
        else
        {
            /*** 3.4 Write payload ****/
            /* The BSP fills unused lanes of the last word with 0xFF. */
            if (!FirmwareWriter_Access())
            {
                FirmwareWriter_Abort();
                return FIRMWARE_WRITER_ERROR_PROTECTED;
            }
            const flash_status_t status = Flash_Write(
                sg_writer.p_slot->base + base, p_word, index + count);
            if (BSP_FLASH_OK != status)
            {
                FirmwareWriter_Abort();
                return FIRMWARE_WRITER_ERROR_WRITE;
            }
        }
    }
    return FIRMWARE_WRITER_OK;
}

/**
 * @brief Compare a retransmission with bytes already accepted by Write.
 * @param[in] offset : Start of the previous fragment.
 * @param[in] p_data : Repeated payload.
 * @param[in] length : Bytes to compare, excluding padding.
 * @return OK for identical data, ERROR_OFFSET for a mismatch or overlap,
 *         ERROR_READ on Flash failure, or an argument or state error.
 * @note Never advance progress or reprogram an accepted Flash word.
 */
firmware_writer_status_t FirmwareWriter_Compare(
                                    const uint32_t                       offset,
                                    const uint8_t * const                p_data,
                                    const uint32_t                       length
                                                                               )
{
    const firmware_writer_status_t check = FirmwareWriter_Check(WRITER_WRITING);
    if (FIRMWARE_WRITER_OK != check)
    {
        return check;
    }
    if ((NULL == p_data) || (0U == length))
    {
        return FIRMWARE_WRITER_ERROR_ARGUMENT;
    }
    if ((offset >= sg_writer.received) ||
        (length > (sg_writer.received - offset)))
    {
        return FIRMWARE_WRITER_ERROR_OFFSET;
    }

    /* The first word and an incomplete non-final word live only in RAM. */
    const uint32_t staged = sg_writer.received -
                            (sg_writer.received % BSP_FLASH_WORD_BYTES);
    uint8_t block[BSP_FLASH_WORD_BYTES];
    uint32_t used = 0U;
    while (used < length)
    {
        const uint32_t pos   =                    offset + used;
        const uint32_t index =       pos % BSP_FLASH_WORD_BYTES;
        const uint32_t space =     BSP_FLASH_WORD_BYTES - index;
        const uint32_t left  =                    length - used;
        const uint32_t count =     (left < space) ? left : space;
        const uint8_t *p_bytes = block;
        if (pos < BSP_FLASH_WORD_BYTES)
        {
            p_bytes = (const uint8_t *)sg_writer.head + index;
        }
        else if ((pos >= staged) &&
                 (sg_writer.received < sg_writer.image.size_bytes))
        {
            p_bytes = &sg_writer.word[index];
        }
        else if (BSP_FLASH_OK != Flash_Read(sg_writer.p_slot->base + pos,
                                            block, count))
        {
            return FIRMWARE_WRITER_ERROR_READ;
        }

        if (0 != memcmp(p_bytes, &p_data[used], count))
        {
            return FIRMWARE_WRITER_ERROR_OFFSET;
        }
        used += count;
    }
    return FIRMWARE_WRITER_OK;
}

/**
 * @brief Check the complete image and program the initial Flash word last.
 *
 * @par Processing steps
 * 1. Require all bytes before starting the CRC calculation.
 * 2. Combine the staged first word and Flash readback, excluding padding.
 * 3. Verify the checksum before making the reset vector visible.
 *
 * @return firmware_writer_status_t : Verification and commit result.
 * @retval FIRMWARE_WRITER_OK          The CRC matched and the first word was
 *                                     verified.
 * @retval FIRMWARE_WRITER_ERROR_STATE No transfer is open.
 * @retval FIRMWARE_WRITER_ERROR_SIZE  More image bytes are required.
 * @retval FIRMWARE_WRITER_ERROR_READ  A payload read failed.
 * @retval FIRMWARE_WRITER_ERROR_CRC   CRC calculation failed or the checksum
 *                                     differs from the expected value.
 * @retval FIRMWARE_WRITER_ERROR_WRITE Writing or verifying the first word
 *                                     failed.
 *
 * @note An incomplete session may continue. A complete attempt closes the
 *       session even on failure. Only success permits the caller to mark the
 *       new image pending.
 */
firmware_writer_status_t FirmwareWriter_Finish(void)
{
    /*********** 1. Require a complete transfer ***********/
    const firmware_writer_status_t check = FirmwareWriter_Check(WRITER_WRITING);
    if (FIRMWARE_WRITER_OK != check)
    {
        return check;
    }
    if (sg_writer.received != sg_writer.image.size_bytes)
    {
        return FIRMWARE_WRITER_ERROR_SIZE;
    }

    /******** 2. Start CRC with the staged vectors ********/
    const uint8_t * const p_head = (const uint8_t *)sg_writer.head;
    const uint32_t        base   =          sg_writer.p_slot->base;
    uint32_t              crc    =                              0U;
    if (CRC_STATUS_OK != CRC_Calculate32IsoHdlc(p_head, BSP_FLASH_WORD_BYTES,
                                                &crc))
    {
        FirmwareWriter_Abort();
        return FIRMWARE_WRITER_ERROR_CRC;
    }

    /****** 3. Read and hash the payload from Flash *******/
    uint8_t  block[WRITER_READ_BYTES] =                  {0};
    uint32_t offset                   = BSP_FLASH_WORD_BYTES;
    while (offset < sg_writer.received)
    {
        /* Exclude tail padding from the image checksum. */
        const uint32_t left  = sg_writer.received - offset;
        const uint32_t count = (left < WRITER_READ_BYTES) ?
                               left : WRITER_READ_BYTES;
        if (BSP_FLASH_OK != Flash_Read(base + offset, block, count))
        {
            FirmwareWriter_Abort();
            return FIRMWARE_WRITER_ERROR_READ;
        }
        if (CRC_STATUS_OK != CRC_Update32IsoHdlc(block, count, &crc))
        {
            FirmwareWriter_Abort();
            return FIRMWARE_WRITER_ERROR_CRC;
        }
        offset += count;
    }

    /*********** 4. Compare the final checksum ************/
    /* Each update returns the final CRC for all bytes processed so far. */
    if (sg_writer.image.crc32 != crc)
    {
        FirmwareWriter_Abort();
        return FIRMWARE_WRITER_ERROR_CRC;
    }

    /********* 5. Commit the first word and close *********/
    if (!FirmwareWriter_Access())
    {
        FirmwareWriter_Abort();
        return FIRMWARE_WRITER_ERROR_PROTECTED;
    }
    /* Flash_Write verifies the exact first word used in the CRC. */
    const flash_status_t status =
        Flash_Write(base, p_head, BSP_FLASH_WORD_BYTES);
    FirmwareWriter_Abort();
    return (BSP_FLASH_OK == status) ? FIRMWARE_WRITER_OK :
                                      FIRMWARE_WRITER_ERROR_WRITE;
}

/**************************** Function Definitions ****************************/
