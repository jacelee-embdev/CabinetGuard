/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file eeprom_partition_mgr.c
 *
 * @par dependencies
 * - eeprom_partition_mgr.h
 * - stddef.h, stdint.h, string.h
 * - stm32h7xx.h
 * - crc.h
 * - bsp_eeprom.h, eeprom_layout.h, flash_partition_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Store both cores' A/B boot state in two BL24C16F EEPROM blocks.
 *
 * Processing flow:
 *
 * Validate each copy before comparing sequence numbers. Write the unused
 * or older copy and verify it before publishing a change to the caller.
 * Keep the confirmed slot until the application confirms a trial.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! Serialize each load, update and save sequence.
 *       Initialize the EEPROM driver before opening the record store.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "eeprom_partition_mgr.h" /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <string.h>

#include "stm32h7xx.h"            /* MCU SDK / HAL                            */

#include "crc.h"                  /* Middleware                               */

#include "bsp_eeprom.h"           /* User modules                             */
#include "eeprom_layout.h"
#include "flash_partition_mgr.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define BOOT_LEGACY_MAGIC   (0xB007B007UL)  /* Backup SRAM record tag.        */
#define BOOT_LEGACY_VERSION (1U)            /* Backup SRAM record version.    */

/* Version 1 ends after the CM7 fields, followed by its own sequence and CRC. */
typedef struct boot_record_v1
{
    uint8_t  prefix[offsetof(eeprom_boot_record_t, cm4_active_slot)];
    uint32_t                                                    seq;
    uint32_t                                                  crc32;
} boot_record_v1_t;  /* EEPROM version 1 */

typedef struct boot_legacy
{
    uint32_t                             magic;
    uint32_t                           version;
    uint8_t                        active_slot;
    uint8_t                       pending_slot;
    uint8_t                         boot_trial;
    uint8_t                              flags;
    uint32_t  slot_crc[EEPROM_BOOT_SLOT_COUNT];
    uint32_t slot_size[EEPROM_BOOT_SLOT_COUNT];
    uint32_t                             crc32;
} boot_legacy_t;  /* Original CM7 backup SRAM record */

_Static_assert(44U == sizeof(boot_record_v1_t), "Invalid EEPROM v1 layout");
_Static_assert(32U == sizeof(boot_legacy_t), "Invalid backup SRAM layout");
_Static_assert(EEPROM_BOOT_RECORD_COPY0_OFFSET + EEPROM_BOOT_RECORD_COPY_BYTES
               <= EEPROM_BOOT_RECORD_COPY1_OFFSET, "Boot copies overlap");
_Static_assert(EEPROM_BOOT_RECORD_COPY1_OFFSET + EEPROM_BOOT_RECORD_COPY_BYTES
               <= EEPROM_USER_BASE_OFFSET, "Boot copies overlap user data");
_Static_assert(EEPROM_USER_BASE_OFFSET <= BSP_EEPROM_SIZE, "EEPROM overflow");
_Static_assert((0U == FLASH_SLOT_A) && (1U == FLASH_SLOT_B) &&
               (2U == EEPROM_BOOT_SLOT_COUNT), "Unexpected slot indices");

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static uint8_t sg_ready = 0U;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Check both cores' indices before using them as array subscripts.
 */
static int EEPROMBootRecord_ValidSlots(
                                    const eeprom_boot_record_t * const p_record
                                                                              )
{
    return (NULL != p_record) &&
           (p_record->active_slot < EEPROM_BOOT_SLOT_COUNT) &&
           (p_record->pending_slot < EEPROM_BOOT_SLOT_COUNT) &&
           (p_record->cm4_active_slot < EEPROM_BOOT_SLOT_COUNT) &&
           (p_record->cm4_pending_slot < EEPROM_BOOT_SLOT_COUNT);
}

/**
 * @brief Finalize the version 2 header and checksum after a record change.
 */
static eeprom_boot_record_status_t EEPROMBootRecord_Seal(
                                    eeprom_boot_record_t * const       p_record
                                                                              )
{
    if (NULL == p_record)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    p_record->magic      = EEPROM_BOOT_RECORD_MAGIC;
    p_record->struct_ver = EEPROM_BOOT_RECORD_STRUCT_VER;
    p_record->length     = (uint16_t)sizeof(*p_record);

    /* The CRC routine needs a naturally aligned output word. */
    uint32_t crc = 0U;
    const crc_status_t status = CRC_Calculate32IsoHdlc(
        (const uint8_t *)p_record, offsetof(eeprom_boot_record_t, crc32), &crc);
    if (CRC_STATUS_OK != status)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    p_record->crc32 = crc;
    return EEPROM_BOOT_RECORD_OK;
}

/**
 * @brief Check the trailing CRC of a local record snapshot.
 */
static int EEPROMBootRecord_CheckCrc(
                                    const uint8_t * const                p_data,
                                    const size_t                         length,
                                    const uint32_t                     expected
                                                                              )
{
    if ((NULL == p_data) || (0U == length))
    {
        return 0;
    }

    uint32_t crc = 0U;
    const crc_status_t status = CRC_Calculate32IsoHdlc(p_data, length, &crc);
    return (CRC_STATUS_OK == status) && (expected == crc);
}

/**
 * @brief Decode one copy. Distinguish a bad record from an unreadable block.
 * @return OK for a usable copy, DEFAULTS for bad data or ERROR for I/O.
 */
static eeprom_boot_record_status_t EEPROMBootRecord_ReadCopy(
                                    const uint16_t                       offset,
                                    eeprom_boot_record_t * const       p_record
                                                                              )
{
    if ((NULL == p_record) || ((EEPROM_BOOT_RECORD_COPY0_OFFSET != offset) &&
                               (EEPROM_BOOT_RECORD_COPY1_OFFSET != offset)))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    /************ 1. Read the version 2 footprint *************/
    uint8_t * const p_data = (uint8_t *)p_record;
    const eeprom_status_t status =
        EEPROM_Read(offset, p_data, sizeof(*p_record));
    if (BSP_EEPROM_OK != status)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    if (EEPROM_BOOT_RECORD_MAGIC != p_record->magic)
    {
        return EEPROM_BOOT_RECORD_DEFAULTS;
    }

    /************* 2. Check CRC before conversion *************/
    if (EEPROM_BOOT_RECORD_STRUCT_VER_V1 == p_record->struct_ver)
    {
        boot_record_v1_t old = {0};
        memcpy(&old, p_data, sizeof(old));
        if ((sizeof(old) != p_record->length) ||
            !EEPROMBootRecord_CheckCrc(
                p_data, offsetof(boot_record_v1_t, crc32), old.crc32))
        {
            return EEPROM_BOOT_RECORD_DEFAULTS;
        }

        /* A zeroed CM4 state selects A with no pending trial. */
        memset(p_record, 0, sizeof(*p_record));
        memcpy(p_record, old.prefix, sizeof(old.prefix));
        p_record->seq = old.seq;
        if (EEPROM_BOOT_RECORD_OK != EEPROMBootRecord_Seal(p_record))
        {
            return EEPROM_BOOT_RECORD_ERROR;
        }
    }
    else if ((EEPROM_BOOT_RECORD_STRUCT_VER != p_record->struct_ver) ||
             (sizeof(*p_record) != p_record->length) ||
             !EEPROMBootRecord_CheckCrc(p_data,
                 offsetof(eeprom_boot_record_t, crc32), p_record->crc32))
    {
        return EEPROM_BOOT_RECORD_DEFAULTS;
    }

    return EEPROMBootRecord_ValidSlots(p_record) ?
           EEPROM_BOOT_RECORD_OK : EEPROM_BOOT_RECORD_DEFAULTS;
}

/**
 * @brief Find the newest copy and optionally choose the next write address.
 * @param[out] p_latest : Receives the newest valid record.
 * @param[out] p_target : NULL for load. A write requires two readable blocks.
 * @note Compare modulo 2^32. Prefer copy 0 on a tie and keep it intact.
 */
static eeprom_boot_record_status_t EEPROMBootRecord_Scan(
                                    eeprom_boot_record_t * const       p_latest,
                                    uint16_t * const                   p_target
                                                                              )
{
    if ((NULL == p_latest) || (0U == sg_ready))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    /*********** 1. Read both copies independently ************/
    eeprom_boot_record_t other = {0};
    const eeprom_boot_record_status_t first = EEPROMBootRecord_ReadCopy(
        EEPROM_BOOT_RECORD_COPY0_OFFSET, p_latest);
    const eeprom_boot_record_status_t second = EEPROMBootRecord_ReadCopy(
        EEPROM_BOOT_RECORD_COPY1_OFFSET, &other);
    const int read_error = (EEPROM_BOOT_RECORD_ERROR == first) ||
                           (EEPROM_BOOT_RECORD_ERROR == second);
    if ((NULL != p_target) && read_error)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    if ((EEPROM_BOOT_RECORD_OK != first) && (EEPROM_BOOT_RECORD_OK != second))
    {
        if (NULL != p_target)
        {
            *p_target = EEPROM_BOOT_RECORD_COPY0_OFFSET;
        }
        return read_error ? EEPROM_BOOT_RECORD_ERROR :
                            EEPROM_BOOT_RECORD_DEFAULTS;
    }

    /************ 2. Select the newest valid copy *************/
    int use_second = (EEPROM_BOOT_RECORD_OK != first);
    if ((EEPROM_BOOT_RECORD_OK == first) && (EEPROM_BOOT_RECORD_OK == second))
    {
        const uint32_t delta = other.seq - p_latest->seq;
        use_second = (0U != delta) && (delta <= UINT32_MAX / 2U);
    }
    if (use_second)
    {
        *p_latest = other;
    }
    if (NULL != p_target)
    {
        *p_target = use_second ? EEPROM_BOOT_RECORD_COPY0_OFFSET :
                                 EEPROM_BOOT_RECORD_COPY1_OFFSET;
    }
    return EEPROM_BOOT_RECORD_OK;
}

/**
 * @brief Import an old CM7 record only if backup SRAM is already accessible.
 * @note Never enable the backup domain or overwrite a valid EEPROM copy.
 */
static eeprom_boot_record_status_t EEPROMBootRecord_Migrate(
                                    eeprom_boot_record_t * const       p_record
                                                                              )
{
    if (NULL == p_record)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    if (0U == (RCC->AHB4ENR & RCC_AHB4ENR_BKPRAMEN))
    {
        return EEPROM_BOOT_RECORD_DEFAULTS;
    }

    boot_legacy_t old = {0};
    memcpy(&old, (const void *)D3_BKPSRAM_BASE, sizeof(old));
    if ((BOOT_LEGACY_MAGIC != old.magic) ||
        (BOOT_LEGACY_VERSION != old.version) ||
        (old.active_slot >= EEPROM_BOOT_SLOT_COUNT) ||
        (old.pending_slot >= EEPROM_BOOT_SLOT_COUNT) ||
        !EEPROMBootRecord_CheckCrc((const uint8_t *)&old,
                                   offsetof(boot_legacy_t, crc32), old.crc32))
    {
        return EEPROM_BOOT_RECORD_DEFAULTS;
    }

    eeprom_boot_record_t next = *p_record;
    next.active_slot  =  old.active_slot;
    next.pending_slot = old.pending_slot;
    next.boot_trial   =   old.boot_trial;
    next.flags        =        old.flags;
    memcpy(next.app_size, old.slot_size, sizeof(old.slot_size));
    memcpy(next.app_crc, old.slot_crc, sizeof(old.slot_crc));

    const eeprom_boot_record_status_t status = EEPROMBootRecord_Save(&next);
    if (EEPROM_BOOT_RECORD_OK == status)
    {
        *p_record = next;
    }
    return status;
}

/**
 * @brief Check the EEPROM driver and initialize record access.
 * @retval EEPROM_BOOT_RECORD_OK    The driver is ready.
 * @retval EEPROM_BOOT_RECORD_ERROR The driver is unavailable.
 */
eeprom_boot_record_status_t EEPROMBootRecord_Init(void)
{
    const eeprom_status_t status = EEPROM_IsReady();
    sg_ready = (BSP_EEPROM_OK == status) ? 1U : 0U;
    return (0U != sg_ready) ? EEPROM_BOOT_RECORD_OK : EEPROM_BOOT_RECORD_ERROR;
}

/**
 * @brief Query the initialization state without accessing the bus.
 * @retval 1 Record access is ready.
 * @retval 0 Record access is unavailable.
 */
int EEPROMBootRecord_IsReady(void)
{
    return (0U != sg_ready);
}

/**
 * @brief Load the newest valid copy by sequence number.
 *
 * @param[out] p_record : Destination for the record or defaults.
 * @retval EEPROM_BOOT_RECORD_OK       A valid record was loaded.
 * @retval EEPROM_BOOT_RECORD_DEFAULTS No record loaded. Both cores default
 *                                     to slot A with no trial pending.
 * @retval EEPROM_BOOT_RECORD_ERROR    Invalid destination or EEPROM error.
 *
 * @note A version 1 record supplies CM7 data only. CM4 defaults to slot A.
 */
eeprom_boot_record_status_t EEPROMBootRecord_Load(
                                    eeprom_boot_record_t * const       p_record
                                                                              )
{
    if (NULL == p_record)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    /************ 1. Select a valid EEPROM record *************/
    eeprom_boot_record_status_t status = EEPROM_BOOT_RECORD_DEFAULTS;
    if (0U != sg_ready)
    {
        status = EEPROMBootRecord_Scan(p_record, NULL);
        if (EEPROM_BOOT_RECORD_OK == status)
        {
            return status;
        }
    }

    /********** 2. Supply a complete default record ***********/
    memset(p_record, 0, sizeof(*p_record));
    p_record->seq = 1U;
    if (EEPROM_BOOT_RECORD_OK != EEPROMBootRecord_Seal(p_record))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    /* Never migrate or initialize storage after a bus error. */
    if ((0U == sg_ready) || (EEPROM_BOOT_RECORD_ERROR == status))
    {
        return status;
    }
    return EEPROMBootRecord_Migrate(p_record);
}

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
                                                                              )
{
    if (!EEPROMBootRecord_ValidSlots(p_record) || (0U == sg_ready))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    /********** 1. Keep the newest valid copy intact **********/
    uint16_t              target =  0U;
    eeprom_boot_record_t current = {0};
    const eeprom_boot_record_status_t status =
        EEPROMBootRecord_Scan(&current, &target);
    if (EEPROM_BOOT_RECORD_ERROR == status)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    eeprom_boot_record_t next = *p_record;
    next.seq = ((EEPROM_BOOT_RECORD_OK == status) ?
                current.seq : p_record->seq) + 1U;
    if (EEPROM_BOOT_RECORD_OK != EEPROMBootRecord_Seal(&next))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    /********* 2. Write and verify the entire record **********/
    const eeprom_status_t write_status =
        EEPROM_Write(target, (const uint8_t *)&next, sizeof(next));
    if (BSP_EEPROM_OK != write_status)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    const eeprom_status_t read_status =
        EEPROM_Read(target, (uint8_t *)&current, sizeof(current));
    if ((BSP_EEPROM_OK != read_status) ||
        (0 != memcmp(&current, &next, sizeof(next))))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    *p_record = next;
    return EEPROM_BOOT_RECORD_OK;
}

/**
 * @brief Publish an edited snapshot only after a verified EEPROM write.
 */
static eeprom_boot_record_status_t EEPROMBootRecord_Apply(
                                    eeprom_boot_record_t * const       p_record,
                                    eeprom_boot_record_t * const         p_next
                                                                              )
{
    if ((NULL == p_record) || (NULL == p_next))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    const eeprom_boot_record_status_t status = EEPROMBootRecord_Save(p_next);
    if (EEPROM_BOOT_RECORD_OK == status)
    {
        *p_record = *p_next;
    }
    return status;
}

/**
 * @brief Check the recorded CM7 image length against the slot capacity.
 * @param[in] p_record : Loaded boot record.
 * @param[in] slot     : CM7 slot A or B.
 * @retval 1 The nonzero image length fits the slot.
 * @retval 0 Invalid input or length. No firmware bytes are checked.
 */
int EEPROMBootRecord_SlotImageValid(
                                    const eeprom_boot_record_t * const p_record,
                                    const flash_slot_t                     slot
                                                                              )
{
    if (NULL == p_record)
    {
        return 0;
    }
    const flash_partition_t * const p_info =
        FlashPartition_GetInfo(FLASH_CORE_CM7, slot);
    return (NULL != p_info) && (0U != p_record->app_size[slot]) &&
           (p_record->app_size[slot] <= p_info->size_bytes);
}

/**
 * @brief Clear the recorded CM7 image details without erasing Flash.
 * @param[in,out] p_record : Loaded boot record.
 * @param[in]     slot     : CM7 slot A or B.
 * @retval EEPROM_BOOT_RECORD_OK    The cleared record was saved.
 * @retval EEPROM_BOOT_RECORD_ERROR Invalid input or save failed.
 */
eeprom_boot_record_status_t EEPROMBootRecord_ClearSlotImage(
                                    eeprom_boot_record_t * const       p_record,
                                    const flash_slot_t                     slot
                                                                              )
{
    if ((NULL == p_record) || ((FLASH_SLOT_A != slot) &&
                              (FLASH_SLOT_B != slot)))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    eeprom_boot_record_t next = *p_record;
    next.app_version[slot] = 0U;
    next.app_size[slot]    = 0U;
    next.app_crc[slot]     = 0U;
    return EEPROMBootRecord_Apply(p_record, &next);
}

/** Re-read both copies under the writer's exclusive ownership. */
eeprom_boot_record_status_t EEPROMBootRecord_ClearCM4SlotImage(
                                    const flash_slot_t                  running,
                                    const flash_slot_t                   target
                                                                               )
{
    if ((0U == sg_ready) || (FLASH_SLOT_INVALID == target) ||
        (target != FlashPartition_InactiveSlot(running)))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    /* A write scan rejects I/O errors even when one copy is readable.
     * Blank devices use the same A/A defaults as EEPROMBootRecord_Load. */
    eeprom_boot_record_t record = {0};
    uint16_t offset = 0U;
    const eeprom_boot_record_status_t status =
        EEPROMBootRecord_Scan(&record, &offset);
    if (EEPROM_BOOT_RECORD_ERROR == status)
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    if (EEPROM_BOOT_RECORD_DEFAULTS == status)
    {
        memset(&record, 0, sizeof(record));
    }
    if ((record.active_slot != FlashPartition_RunningSlot()) ||
        (record.cm4_active_slot != running) ||
        (0U != (record.flags & EEPROM_BOOT_RECORD_FLAG_PENDING)) ||
        (0U != (record.cm4_flags & EEPROM_BOOT_RECORD_FLAG_CM4_PENDING)))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }
    if ((0U == record.cm4_app_version[target]) &&
        (0U == record.cm4_app_size[target]) &&
        (0U == record.cm4_app_crc[target]))
    {
        return EEPROM_BOOT_RECORD_OK;
    }
    record.cm4_app_version[target] = 0U;
    record.cm4_app_size[target]    = 0U;
    record.cm4_app_crc[target]     = 0U;
    return EEPROMBootRecord_Save(&record);
}

/**
 * @brief Prefer a candidate, then the confirmed slot, then any valid vectors.
 * @note A trial requires image metadata on CM7. Factory images may have
 *       valid vectors before any version or size has been recorded.
 */
static flash_slot_t EEPROMBootRecord_Select(
                                    const eeprom_boot_record_t * const p_record,
                                    const flash_core_t                     core
                                                                              )
{
    if ((NULL == p_record) ||
        ((FLASH_CORE_CM7 != core) && (FLASH_CORE_CM4 != core)))
    {
        return FLASH_SLOT_INVALID;
    }

    /*************** 1. Check the pending image ***************/
    const int cm7 = (FLASH_CORE_CM7 == core);
    const flash_slot_t active = cm7 ? p_record->active_slot :
                                      p_record->cm4_active_slot;
    const flash_slot_t pending = cm7 ? p_record->pending_slot :
                                       p_record->cm4_pending_slot;
    const uint8_t flags = cm7 ? p_record->flags : p_record->cm4_flags;
    const uint8_t mask  = cm7 ? EEPROM_BOOT_RECORD_FLAG_PENDING :
                                EEPROM_BOOT_RECORD_FLAG_CM4_PENDING;
    if ((0U != (flags & mask)) &&
        (!cm7 || EEPROMBootRecord_SlotImageValid(p_record, pending)) &&
        (FLASH_PARTITION_OK == FlashPartition_CheckSlot(core, pending)))
    {
        return pending;
    }

    /************* 2. Prefer the confirmed image **************/
    if (FLASH_PARTITION_OK == FlashPartition_CheckSlot(core, active))
    {
        return active;
    }
    /* Do not retry a rejected candidate through the fallback path. */
    if ((0U != (flags & mask)) && (pending != active))
    {
        return FLASH_SLOT_INVALID;
    }
    if ((FLASH_SLOT_A != active) &&
        (FLASH_PARTITION_OK == FlashPartition_CheckSlot(core, FLASH_SLOT_A)))
    {
        return FLASH_SLOT_A;
    }
    if ((FLASH_SLOT_B != active) &&
        (FLASH_PARTITION_OK == FlashPartition_CheckSlot(core, FLASH_SLOT_B)))
    {
        return FLASH_SLOT_B;
    }
    return FLASH_SLOT_INVALID;
}

/**
 * @brief Consume one count and cancel the request when it reaches zero.
 * @note Pass only a local snapshot. Save it before entering the trial.
 */
static void EEPROMBootRecord_CountTrial(
                                    eeprom_boot_record_t * const       p_record,
                                    const flash_core_t                     core
                                                                              )
{
    if (NULL == p_record)
    {
        return;
    }
    if (FLASH_CORE_CM7 == core)
    {
        if (0U != p_record->boot_trial)
        {
            p_record->boot_trial--;
        }
        if (0U == p_record->boot_trial)
        {
            p_record->flags &= (uint8_t)~EEPROM_BOOT_RECORD_FLAG_PENDING;
            p_record->pending_slot = p_record->active_slot;
        }
    }
    else if (FLASH_CORE_CM4 == core)
    {
        if (0U != p_record->cm4_boot_trial)
        {
            p_record->cm4_boot_trial--;
        }
        if (0U == p_record->cm4_boot_trial)
        {
            p_record->cm4_flags &=
                (uint8_t)~EEPROM_BOOT_RECORD_FLAG_CM4_PENDING;
            p_record->cm4_pending_slot = p_record->cm4_active_slot;
        }
    }
}

/**
 * @brief Persist the trial counter before returning a pending boot target.
 * @note On storage failure or expiry, only a confirmed image may run.
 */
static flash_slot_t EEPROMBootRecord_Prepare(
                                    eeprom_boot_record_t * const       p_record,
                                    const flash_core_t                     core
                                                                              )
{
    const flash_slot_t slot = EEPROMBootRecord_Select(p_record, core);
    if ((NULL == p_record) || (FLASH_SLOT_INVALID == slot))
    {
        return FLASH_SLOT_INVALID;
    }

    /************ 1. Leave normal boots read-only *************/
    const int cm7 = (FLASH_CORE_CM7 == core);
    const uint8_t pending = cm7 ? p_record->pending_slot :
                                  p_record->cm4_pending_slot;
    const uint8_t flags = cm7 ? p_record->flags : p_record->cm4_flags;
    const uint8_t mask  = cm7 ? EEPROM_BOOT_RECORD_FLAG_PENDING :
                                EEPROM_BOOT_RECORD_FLAG_CM4_PENDING;
    if ((0U == (flags & mask)) || (slot != pending))
    {
        return slot;
    }

    /*********** 2. Charge the trial before handoff ***********/
    eeprom_boot_record_t next = *p_record;
    EEPROMBootRecord_CountTrial(&next, core);
    const eeprom_boot_record_status_t status =
        EEPROMBootRecord_Apply(p_record, &next);
    const uint8_t remaining = cm7 ? next.boot_trial : next.cm4_boot_trial;
    if ((EEPROM_BOOT_RECORD_OK == status) && (0U != remaining))
    {
        return slot;
    }

    const flash_slot_t active = cm7 ? p_record->active_slot :
                                      p_record->cm4_active_slot;
    return (FLASH_PARTITION_OK == FlashPartition_CheckSlot(core, active)) ?
           active : FLASH_SLOT_INVALID;
}

/**
 * @brief Select the CM7 slot without updating the trial counter.
 * @param[in] p_record : Loaded boot record.
 * @return CM7 slot index. Check the vectors before handing off control.
 */
flash_slot_t EEPROMBootRecord_SelectBootSlot(
                                    const eeprom_boot_record_t * const p_record
                                                                              )
{
    return EEPROMBootRecord_Select(p_record, FLASH_CORE_CM7);
}

/**
 * @brief Select the CM7 slot and account for a pending trial.
 * @param[in,out] p_record : Loaded record with the CM7 trial state.
 * @return CM7 slot index after applying the trial limit.
 */
flash_slot_t EEPROMBootRecord_PrepareBoot(
                                    eeprom_boot_record_t * const       p_record
                                                                              )
{
    return EEPROMBootRecord_Prepare(p_record, FLASH_CORE_CM7);
}

/**
 * @brief Confirm the pending CM7 slot and clear its trial state.
 * @param[in,out] p_record : Record for the running CM7 trial image.
 * @note The caller must match the running slot to the pending slot first.
 */
void EEPROMBootRecord_CommitPending(eeprom_boot_record_t * const p_record)
{
    if ((NULL == p_record) ||
        (0U == (p_record->flags & EEPROM_BOOT_RECORD_FLAG_PENDING)))
    {
        return;
    }
    eeprom_boot_record_t next = *p_record;
    next.active_slot = next.pending_slot;
    next.boot_trial  =                0U;
    next.flags &= (uint8_t)~EEPROM_BOOT_RECORD_FLAG_PENDING;
    if (EEPROM_BOOT_RECORD_OK == EEPROMBootRecord_Save(&next))
    {
        *p_record = next;
    }
}

/**
 * @brief Account for a failed CM7 trial and clear an exhausted request.
 * @param[in,out] p_record : Loaded record with the failed trial.
 * @note Do not count a trial twice if PrepareBoot already counted it.
 */
void EEPROMBootRecord_OnBootFailure(eeprom_boot_record_t * const p_record)
{
    if ((NULL == p_record) ||
        (0U == (p_record->flags & EEPROM_BOOT_RECORD_FLAG_PENDING)))
    {
        return;
    }
    eeprom_boot_record_t next = *p_record;
    EEPROMBootRecord_CountTrial(&next, FLASH_CORE_CM7);
    if (EEPROM_BOOT_RECORD_OK == EEPROMBootRecord_Save(&next))
    {
        *p_record = next;
    }
}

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
                                    const flash_slot_t                     slot,
                                    const uint32_t             image_size_bytes,
                                    const uint32_t                  image_crc32,
                                    const uint32_t                      version
                                                                              )
{
    const flash_partition_t * const p_info =
        FlashPartition_GetInfo(FLASH_CORE_CM7, slot);
    if ((NULL == p_record) || (NULL == p_info) || (0U == image_size_bytes) ||
        (image_size_bytes > p_info->size_bytes))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    eeprom_boot_record_t next = *p_record;
    next.pending_slot      =                (uint8_t)slot;
    next.app_version[slot] =                      version;
    next.app_size[slot]    =             image_size_bytes;
    next.app_crc[slot]     =                  image_crc32;
    next.boot_trial        = EEPROM_BOOT_RECORD_TRIAL_MAX;
    next.flags |= EEPROM_BOOT_RECORD_FLAG_PENDING;
    return EEPROMBootRecord_Apply(p_record, &next);
}

/**
 * @brief Select the CM4 slot without updating the trial counter.
 * @param[in] p_record : Loaded boot record.
 * @return CM4 slot index. Check the vectors before handing off control.
 */
flash_slot_t EEPROMBootRecord_SelectCM4BootSlot(
                                    const eeprom_boot_record_t * const p_record
                                                                              )
{
    return EEPROMBootRecord_Select(p_record, FLASH_CORE_CM4);
}

/**
 * @brief Select the CM4 slot and account for a pending trial.
 * @param[in,out] p_record : Loaded record with the CM4 trial state.
 * @return CM4 slot index after applying the trial limit.
 */
flash_slot_t EEPROMBootRecord_PrepareCM4Boot(
                                    eeprom_boot_record_t * const       p_record
                                                                              )
{
    return EEPROMBootRecord_Prepare(p_record, FLASH_CORE_CM4);
}

/**
 * @brief Confirm the pending CM4 slot and clear its trial state.
 * @param[in,out] p_record : Record for the running CM4 trial image.
 * @note The caller must match the running slot to the pending slot first.
 */
void EEPROMBootRecord_CommitCM4Pending(eeprom_boot_record_t * const p_record)
{
    if ((NULL == p_record) ||
        (0U == (p_record->cm4_flags & EEPROM_BOOT_RECORD_FLAG_CM4_PENDING)))
    {
        return;
    }
    eeprom_boot_record_t next = *p_record;
    next.cm4_active_slot = next.cm4_pending_slot;
    next.cm4_boot_trial  =                    0U;
    next.cm4_flags &= (uint8_t)~EEPROM_BOOT_RECORD_FLAG_CM4_PENDING;
    if (EEPROM_BOOT_RECORD_OK == EEPROMBootRecord_Save(&next))
    {
        *p_record = next;
    }
}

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
                                    const flash_slot_t                     slot,
                                    const uint32_t             image_size_bytes,
                                    const uint32_t                  image_crc32,
                                    const uint32_t                      version
                                                                              )
{
    const flash_partition_t * const p_info =
        FlashPartition_GetInfo(FLASH_CORE_CM4, slot);
    if ((NULL == p_record) || (NULL == p_info) || (0U == image_size_bytes) ||
        (image_size_bytes > p_info->size_bytes))
    {
        return EEPROM_BOOT_RECORD_ERROR;
    }

    eeprom_boot_record_t next = *p_record;
    next.cm4_pending_slot      =                (uint8_t)slot;
    next.cm4_app_version[slot] =                      version;
    next.cm4_app_size[slot]    =             image_size_bytes;
    next.cm4_app_crc[slot]     =                  image_crc32;
    next.cm4_boot_trial        = EEPROM_BOOT_RECORD_TRIAL_MAX;
    next.cm4_flags |= EEPROM_BOOT_RECORD_FLAG_CM4_PENDING;
    return EEPROMBootRecord_Apply(p_record, &next);
}

/**************************** Function Definitions ****************************/
