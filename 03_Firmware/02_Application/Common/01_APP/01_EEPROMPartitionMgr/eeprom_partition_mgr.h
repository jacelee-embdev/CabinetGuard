/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file eeprom_partition_mgr.h
 *
 * @par dependencies
 * - stddef.h, stdint.h
 * - eeprom_layout.h, flash_partition_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Define the EEPROM boot record for the CM7 and CM4 A/B slots.
 *
 * Processing flow:
 *
 * Initialize the EEPROM driver, then open the record store. Load the newest
 * valid copy before changing either core's state. Save to the older or
 * invalid copy so the other copy remains available during a write.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! Keep both firmware projects byte-compatible.
 *       A single writer must own the entire load, update and save sequence.
 *
 ******************************************************************************/

#ifndef EEPROM_PARTITION_MGR_H
#define EEPROM_PARTITION_MGR_H

/********************************** Includes **********************************/

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

#include "eeprom_layout.h"        /* User modules                             */
#include "flash_partition_mgr.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define EEPROM_BOOT_RECORD_MAGIC            (0x45454D41UL)  /* "EEMA" tag.    */
#define EEPROM_BOOT_RECORD_STRUCT_VER       (2U)            /* Dual-core.     */
#define EEPROM_BOOT_RECORD_STRUCT_VER_V1    (1U)            /* CM7 only.      */
#define EEPROM_BOOT_SLOT_COUNT              (2U)            /* Per core.      */
#define EEPROM_BOOT_RECORD_FLAG_PENDING     (1U << 0)       /* CM7 trial.     */
#define EEPROM_BOOT_RECORD_FLAG_CM4_PENDING (1U << 0)       /* CM4 trial.     */
#define EEPROM_BOOT_RECORD_TRIAL_MAX        (3U)            /* Initial count. */

typedef enum eeprom_boot_record_status
{
    EEPROM_BOOT_RECORD_OK       =  0,     /* Operation succeeded.             */
    EEPROM_BOOT_RECORD_DEFAULTS =  1,     /* Load returned defaults.          */
    EEPROM_BOOT_RECORD_ERROR    = -1,     /* Invalid input or I/O failure.    */
} eeprom_boot_record_status_t;  /* Record operation result */

/* Slot indices use one byte regardless of the compiler's enum width. */
typedef struct __attribute__((packed)) eeprom_boot_record
{
    /******************* Record Header ********************/
    uint32_t                                   magic;  /* Record tag.         */
    uint16_t                              struct_ver;  /* Format version.     */
    uint16_t                                  length;  /* Record bytes.       */

    /********************* CM7 Slots **********************/
    uint8_t                              active_slot;  /* Confirmed slot.     */
    uint8_t                             pending_slot;  /* Trial slot.         */
    uint8_t                               boot_trial;  /* Trial counter.      */
    uint8_t                                    flags;  /* Pending flag.       */
    uint32_t     app_version[EEPROM_BOOT_SLOT_COUNT];  /* Image versions.     */
    uint32_t        app_size[EEPROM_BOOT_SLOT_COUNT];  /* Image bytes.        */
    uint32_t         app_crc[EEPROM_BOOT_SLOT_COUNT];  /* Image CRC32 values. */

    /********************* CM4 Slots **********************/
    uint8_t                          cm4_active_slot;  /* Confirmed slot.     */
    uint8_t                         cm4_pending_slot;  /* Trial slot.         */
    uint8_t                           cm4_boot_trial;  /* Trial counter.      */
    uint8_t                                cm4_flags;  /* Pending flag.       */
    uint32_t cm4_app_version[EEPROM_BOOT_SLOT_COUNT];  /* Image versions.     */
    uint32_t    cm4_app_size[EEPROM_BOOT_SLOT_COUNT];  /* Image bytes.        */
    uint32_t     cm4_app_crc[EEPROM_BOOT_SLOT_COUNT];  /* Image CRC32 values. */

    /************ Copy Selection and Integrity ************/
    uint32_t                                     seq;  /* Copy sequence.      */
    uint32_t                                   crc32;  /* CRC of prior bytes. */
} eeprom_boot_record_t;  /* Little-endian version 2 record */

#if defined(__cplusplus)
static_assert(sizeof(eeprom_boot_record_t) == 72U, "Invalid v2 record size");
static_assert(offsetof(eeprom_boot_record_t, crc32) == 68U, "Bad CRC span");
static_assert(sizeof(eeprom_boot_record_t) <= EEPROM_BOOT_RECORD_COPY_BYTES,
              "Boot record exceeds the reserved EEPROM space");
#else
_Static_assert(sizeof(eeprom_boot_record_t) == 72U, "Invalid v2 record size");
_Static_assert(offsetof(eeprom_boot_record_t, crc32) == 68U, "Bad CRC span");
_Static_assert(sizeof(eeprom_boot_record_t) <= EEPROM_BOOT_RECORD_COPY_BYTES,
               "Boot record exceeds the reserved EEPROM space");
#endif  /* __cplusplus */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

/**
 * @brief Check the EEPROM driver and initialize record access.
 * @retval EEPROM_BOOT_RECORD_OK    The driver is ready.
 * @retval EEPROM_BOOT_RECORD_ERROR The driver is unavailable.
 */
eeprom_boot_record_status_t EEPROMBootRecord_Init(void);

/**
 * @brief Query the initialization state without accessing the bus.
 * @retval 1 Record access is ready.
 * @retval 0 Record access is unavailable.
 */
int EEPROMBootRecord_IsReady(void);

/**
 * @brief Load the newest valid copy by sequence number.
 *
 * @param[out] p_record : Destination for the record or defaults.
 * @retval EEPROM_BOOT_RECORD_OK       A valid record was loaded.
 * @retval EEPROM_BOOT_RECORD_DEFAULTS No record loaded. Both cores default
 *                                     to slot A with no trial pending.
 * @retval EEPROM_BOOT_RECORD_ERROR    Invalid destination.
 *
 * @note A version 1 record supplies CM7 data only. CM4 defaults to slot A.
 */
eeprom_boot_record_status_t EEPROMBootRecord_Load(
                                    eeprom_boot_record_t * const       p_record
                                                                              );

/**
 * @brief Write one copy, preferring an invalid copy over the older one.
 *
 * @param[in,out] p_record : Record with updated sequence and CRC32 on success.
 * @retval EEPROM_BOOT_RECORD_OK    The write completed.
 * @retval EEPROM_BOOT_RECORD_ERROR Invalid input or EEPROM access failed.
 *
 * @note CRC-32/ISO-HDLC covers all bytes preceding the crc32 field.
 */
eeprom_boot_record_status_t EEPROMBootRecord_Save(
                                    eeprom_boot_record_t * const       p_record
                                                                              );

/**
 * @brief Select the CM7 slot without updating the trial counter.
 * @param[in] p_record : Loaded boot record.
 * @return CM7 slot index. Check the vectors before handing off control.
 */
flash_slot_t EEPROMBootRecord_SelectBootSlot(
                                    const eeprom_boot_record_t * const p_record
                                                                              );

/**
 * @brief Select the CM7 slot and account for a pending trial.
 * @param[in,out] p_record : Loaded record with the CM7 trial state.
 * @return CM7 slot index after applying the trial limit.
 */
flash_slot_t EEPROMBootRecord_PrepareBoot(
                                    eeprom_boot_record_t * const       p_record
                                                                              );

/**
 * @brief Confirm the pending CM7 slot and clear its trial state.
 * @param[in,out] p_record : Record for the running CM7 trial image.
 * @note The caller must match the running slot to the pending slot first.
 */
void EEPROMBootRecord_CommitPending(eeprom_boot_record_t * const p_record);

/**
 * @brief Account for a failed CM7 trial and clear an exhausted request.
 * @param[in,out] p_record : Loaded record with the failed trial.
 * @note Do not count a trial twice if PrepareBoot already counted it.
 */
void EEPROMBootRecord_OnBootFailure(eeprom_boot_record_t * const p_record);

/**
 * @brief Check the recorded CM7 image length against the slot capacity.
 * @param[in] p_record : Loaded boot record.
 * @param[in] slot     : CM7 slot A or B.
 * @retval 1 The nonzero image length fits the slot.
 * @retval 0 Invalid input or length. No firmware bytes are checked.
 */
int EEPROMBootRecord_SlotImageValid(
                                    const eeprom_boot_record_t * const p_record,
                                    flash_slot_t                           slot
                                                                              );

/**
 * @brief Clear the recorded CM7 image details without erasing Flash.
 * @param[in,out] p_record : Loaded boot record.
 * @param[in]     slot     : CM7 slot A or B.
 * @retval EEPROM_BOOT_RECORD_OK    The cleared record was saved.
 * @retval EEPROM_BOOT_RECORD_ERROR Invalid input or save failed.
 */
eeprom_boot_record_status_t EEPROMBootRecord_ClearSlotImage(
                                    eeprom_boot_record_t * const       p_record,
                                    flash_slot_t                           slot
                                                                              );

/**
 * @brief Clear only the inactive CM4 image details before Bank 2 erasure.
 * @param[in] running : Confirmed CM4 slot.
 * @param[in] target  : Opposite slot selected for writing.
 * @return Error on unreadable copies, slot mismatch, trial or save failure.
 * @note Called by the CM7 writer while it owns a confirmed CM4 hold.
 */
eeprom_boot_record_status_t EEPROMBootRecord_ClearCM4SlotImage(
                                    flash_slot_t                        running,
                                    flash_slot_t                         target
                                                                              );

/**
 * @brief Request a CM7 trial after the image has passed verification.
 * @param[in,out] p_record         : Loaded boot record.
 * @param[in]     slot             : Target CM7 slot.
 * @param[in]     image_size_bytes : Binary length excluding Flash padding.
 * @param[in]     image_crc32      : CRC32 of the verified image.
 * @param[in]     version          : Firmware version for this slot.
 * @retval EEPROM_BOOT_RECORD_OK    The pending request was saved.
 * @retval EEPROM_BOOT_RECORD_ERROR Invalid input or save failed.
 */
eeprom_boot_record_status_t EEPROMBootRecord_SetPending(
                                    eeprom_boot_record_t * const       p_record,
                                    flash_slot_t                           slot,
                                    uint32_t                   image_size_bytes,
                                    uint32_t                        image_crc32,
                                    uint32_t                            version
                                                                              );

/**
 * @brief Select the CM4 slot without updating the trial counter.
 * @param[in] p_record : Loaded boot record.
 * @return CM4 slot index. Check the vectors before handing off control.
 */
flash_slot_t EEPROMBootRecord_SelectCM4BootSlot(
                                    const eeprom_boot_record_t * const p_record
                                                                              );

/**
 * @brief Select the CM4 slot and account for a pending trial.
 * @param[in,out] p_record : Loaded record with the CM4 trial state.
 * @return CM4 slot index after applying the trial limit.
 */
flash_slot_t EEPROMBootRecord_PrepareCM4Boot(
                                    eeprom_boot_record_t * const       p_record
                                                                              );

/**
 * @brief Confirm the pending CM4 slot and clear its trial state.
 * @param[in,out] p_record : Record for the running CM4 trial image.
 * @note The caller must match the running slot to the pending slot first.
 */
void EEPROMBootRecord_CommitCM4Pending(eeprom_boot_record_t * const p_record);

/**
 * @brief Request a CM4 trial after the image has passed verification.
 * @param[in,out] p_record         : Loaded boot record.
 * @param[in]     slot             : Target CM4 slot.
 * @param[in]     image_size_bytes : Binary length excluding Flash padding.
 * @param[in]     image_crc32      : CRC32 of the verified image.
 * @param[in]     version          : Firmware version for this slot.
 * @retval EEPROM_BOOT_RECORD_OK    The pending request was saved.
 * @retval EEPROM_BOOT_RECORD_ERROR Invalid input or save failed.
 */
eeprom_boot_record_status_t EEPROMBootRecord_SetCM4Pending(
                                    eeprom_boot_record_t * const       p_record,
                                    flash_slot_t                           slot,
                                    uint32_t                   image_size_bytes,
                                    uint32_t                        image_crc32,
                                    uint32_t                            version
                                                                              );

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* EEPROM_PARTITION_MGR_H */
