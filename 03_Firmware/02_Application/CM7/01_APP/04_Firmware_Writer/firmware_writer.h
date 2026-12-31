/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file firmware_writer.h
 *
 * @par dependencies
 * - stdint.h
 * - flash_partition_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Write one CM7 or CM4 application image from the CM7 OTA task.
 *
 * Processing flow:
 *
 * Begin with a confirmed running slot and the target image description.
 * Send consecutive fragments from offset zero. Finish verifies the payload
 * and commits the initial vectors. Abort on disconnect or cancellation.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! Synchronous, single owner, non-reentrant.
 *       Use privileged CM7 task context. For CM4, acquire a coordinator
 *       hold before Prepare and release it after Finish or Abort, including
 *       on errors. No trial is requested here. Exclude DMA and raw Flash
 *       users throughout the transfer.
 *
 ******************************************************************************/

#ifndef __FIRMWARE_WRITER_H__
#define __FIRMWARE_WRITER_H__

/********************************** Includes **********************************/

#include <stdint.h>               /* C standard library                       */

#include "flash_partition_mgr.h"  /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef struct firmware_image
{
    flash_core_t       core;  /* Target application core.                     */
    flash_slot_t       slot;  /* Target slot used at link time.               */
    uint32_t     size_bytes;  /* Exact binary size without Flash padding.     */
    uint32_t          crc32;  /* CRC-32/ISO-HDLC of the binary.               */
} firmware_image_t;  /* Image description */

typedef enum firmware_writer_status
{
    FIRMWARE_WRITER_OK              =   0,  /* Operation completed.           */
    FIRMWARE_WRITER_ERROR_ARGUMENT  =  -1,  /* Invalid input or target.       */
    FIRMWARE_WRITER_ERROR_STATE     =  -2,  /* Wrong session state.           */
    FIRMWARE_WRITER_ERROR_PROTECTED =  -3,  /* Unsafe running or target slot. */
    FIRMWARE_WRITER_ERROR_SIZE      =  -4,  /* Invalid image or chunk size.   */
    FIRMWARE_WRITER_ERROR_OFFSET    =  -5,  /* Missing or repeated bytes.     */
    FIRMWARE_WRITER_ERROR_ERASE     =  -6,  /* Slot erase failed.             */
    FIRMWARE_WRITER_ERROR_WRITE     =  -7,  /* Flash programming failed.      */
    FIRMWARE_WRITER_ERROR_READ      =  -8,  /* Flash read failed.             */
    FIRMWARE_WRITER_ERROR_VECTORS   =  -9,  /* Invalid stack or reset vector. */
    FIRMWARE_WRITER_ERROR_CRC       = -10,  /* Image CRC check failed.        */
    FIRMWARE_WRITER_ERROR_RECORD    = -11,  /* CM4 metadata unsafe or stale.  */
} firmware_writer_status_t;  /* Result of one writer operation */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Stage a validated target without touching Flash or EEPROM.
 * @param[in] p_image : Core, inactive slot and exact binary size.
 * @param[in] running : Confirmed running slot on the target core.
 * @return FIRMWARE_WRITER_OK or the same input errors as Begin.
 * @note Follow with Erase and Start, or Abort on cancellation.
 */
firmware_writer_status_t FirmwareWriter_Prepare(
                                    const firmware_image_t * const      p_image,
                                    flash_slot_t                        running
                                                                              );

/**
 * @brief Erase the entire prepared slot and verify the erased contents.
 * @return Writer status, including ERROR_RECORD or ERROR_PROTECTED.
 * @note The caller invalidates CM7 metadata. For CM4 the writer verifies
 *       the running slot and clears the old image details before erasing.
 */
firmware_writer_status_t FirmwareWriter_Erase(void);

/**
 * @brief Supply the expected CRC and allow writes to the erased slot.
 * @param[in] crc32 : CRC-32/ISO-HDLC of the unpadded image.
 * @return FIRMWARE_WRITER_OK or FIRMWARE_WRITER_ERROR_STATE.
 */
firmware_writer_status_t FirmwareWriter_Start(uint32_t crc32);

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
                                    flash_slot_t                        running
                                                                              );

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
                                    uint32_t                             offset,
                                    const uint8_t * const                p_data,
                                    uint32_t                             length
                                                                              );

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
                                    uint32_t                             offset,
                                    const uint8_t * const                p_data,
                                    uint32_t                             length
                                                                              );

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
firmware_writer_status_t FirmwareWriter_Finish(void);

/**
 * @brief Close the current transfer without modifying Flash.
 *
 * @return None.
 *
 * @note Safe when idle. Another task cannot abort this owner's session.
 *       Restarting with Begin erases the destination again.
 */
void FirmwareWriter_Abort(void);

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __FIRMWARE_WRITER_H__ */
