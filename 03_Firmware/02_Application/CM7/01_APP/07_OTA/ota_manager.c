/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file ota_manager.c
 *
 * @par dependencies
 * - ota_manager.h, stdbool.h, stddef.h, stdint.h, string.h
 * - stm32h7xx_hal.h, crc.h, flash_layout.h
 * - flash_partition_mgr.h, eeprom_partition_mgr.h, firmware_writer.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Select the inactive CM7 slot and handle SOIP v2 sessions.
 *
 * Processing flow:
 *
 * Report the linked image separately from the confirmed boot record.
 * Bind BEGIN_SESSION to the opposite slot. Check the token and command
 * order before erasing or writing. Leave the first Flash word in RAM
 * until VERIFY checks the complete binary. Arm the trial only after
 * reading the committed vectors back from Flash.
 *
 * @version v0.8.8 2026-12-31
 *
 * @note 1 tab == 4 spaces! The session token is not authentication.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "ota_manager.h"          /* Module header                            */

#include <stdbool.h>              /* C standard library                       */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "crc.h"                  /* Middleware                               */

#include "flash_layout.h"         /* System configuration                     */

#include "flash_partition_mgr.h"  /* User modules                             */
#include "eeprom_partition_mgr.h"
#include "firmware_writer.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define OTA_CM7_BYTES   (FLASH_CM4_STUB_BASE - FLASH_CM7_BOOT_BASE)
#define OTA_TOKEN_BYTES (4U)     /* Little-endian host nonce or device token. */

/* Status, three length-prefixed strings, three words and six slot bytes. */
#define OTA_INFO_BYTES (1U + sizeof(OTA_DEVICE_NAME) + sizeof(OTA_BOOT_NAME) + \
                        sizeof(OTA_PROTOCOL_NAME) + 12U + 6U)

_Static_assert((sizeof(OTA_DEVICE_NAME) <= 33U) &&
               (sizeof(OTA_BOOT_NAME) <= 17U) &&
               (sizeof(OTA_PROTOCOL_NAME) <= 17U), "Qt text limit exceeded");
_Static_assert((OTA_INFO_BYTES <= OTA_MAX_PAYLOAD_BYTES) &&
               (OTA_INFO_BYTES + OTA_HEADER_BYTES + OTA_CRC_BYTES <=
                OTA_BLOCK_BYTES), "GET_INFO must fit one TX block");
_Static_assert((OTA_CHUNK_BYTES > 0U) && (OTA_DATA_PREFIX_BYTES == 8U),
               "DATA requires a token, offset and nonempty chunk");
_Static_assert((OTA_SESSION_TIMEOUT_MS > 0U) &&
               (OTA_SESSION_TIMEOUT_MS < UINT32_MAX / 2U), "Invalid timeout");

typedef struct ota_session
{
    ota_state_t                   state;  /* Current step.                    */
    const flash_partition_t   *p_target;  /* Inactive partition.              */
    uint32_t                      token;  /* Zero outside a session.          */
    uint32_t                       size;  /* Exact binary length.             */
    uint32_t                      crc32;  /* Declared at START_TRANSFER.      */
    uint32_t                   received;  /* Next new offset, no padding.     */
    uint32_t                    last_ms;  /* Last accepted session command.   */
} ota_session_t;  /* RAM only, owned by the OTA task                          */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static ota_session_t sg_session = {.state = OTA_STATE_IDLE};

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Check whether a successful VERIFY has committed the trial.
 * @return True once the pending record has passed EEPROM readback.
 */
bool OTAManager_Verified(void)
{
    return OTA_STATE_VERIFIED == sg_session.state;
}

/**
 * @brief Discard the target and invalidate the token without resetting CM7.
 */
void OTAManager_Reset(void)
{
    /* A lost connection cannot cancel a persistent trial request. */
    if (OTAManager_Verified())
    {
        return;
    }
    FirmwareWriter_Abort();
    sg_session = (ota_session_t){.state = OTA_STATE_IDLE};
}

/**
 * @brief Expire an inactive session even across a HAL millisecond rollover.
 */
void OTAManager_Poll(void)
{
    if (!OTAManager_Verified() && (OTA_STATE_IDLE != sg_session.state) &&
        ((HAL_GetTick() - sg_session.last_ms) >= OTA_SESSION_TIMEOUT_MS))
    {
        OTAManager_Reset();
    }
}

/**
 * @brief Copy a possibly unaligned SOIP word on the little-endian STM32.
 * @param[in] p_data : Four validated payload bytes.
 * @return Word value.
 */
static uint32_t OTAManager_ReadWord(const uint8_t * const p_data)
{
    uint32_t value = 0U;
    (void)memcpy(&value, p_data, sizeof(value));
    return value;
}

/**
 * @brief Append a Qt length-prefixed string without its terminator.
 * @param[out] p_out  : Space reserved by OTA_INFO_BYTES.
 * @param[in]  p_text : Fixed configuration string.
 * @return First free byte after the string.
 */
static uint8_t *OTAManager_PutText(uint8_t * const p_out,
                                   const char * const p_text)
{
    const size_t length = strlen(p_text);
    p_out[0] = (uint8_t)length;
    (void)memcpy(&p_out[1], p_text, length);
    return &p_out[1U + length];
}

/**
 * @brief Fill the GET_INFO fields after the status byte.
 * @param[out] p_out    : Reserved GET_INFO data area.
 * @param[in]  running  : Linked CM7 slot.
 * @param[in]  inactive : Opposite slot on the same core.
 * @param[in]  base     : Address of that inactive slot.
 * @param[in]  p_record : Snapshot of confirmed and trial boot data.
 */
static void OTAManager_Info(
                                    uint8_t * const                       p_out,
                                    const flash_slot_t                  running,
                                    const flash_slot_t                 inactive,
                                    const uint32_t                         base,
                                    const eeprom_boot_record_t * const p_record
                                                                              )
{
    const uint32_t     chip_id = HAL_GetUIDw0();
    const uint32_t flash_bytes =  OTA_CM7_BYTES;
    uint8_t *p_next = OTAManager_PutText(p_out, OTA_DEVICE_NAME);
    (void)memcpy(p_next, &chip_id, sizeof(chip_id));
    p_next = OTAManager_PutText(p_next + sizeof(chip_id), OTA_BOOT_NAME);
    (void)memcpy(p_next, &flash_bytes, sizeof(flash_bytes));
    p_next += sizeof(flash_bytes);
    (void)memcpy(p_next, &base, sizeof(base));
    p_next = OTAManager_PutText(p_next + sizeof(base), OTA_PROTOCOL_NAME);

    p_next[0] = (uint8_t)running;
    p_next[1] = (uint8_t)inactive;
    p_next[2] = p_record->active_slot;
    p_next[3] = p_record->pending_slot;
    p_next[4] = p_record->flags;
    p_next[5] = p_record->boot_trial;
}

/**
 * @brief Resolve the same CM7 target for GET_INFO and BEGIN_SESSION.
 * @param[in]  p_frame  : Validated query or four-byte host nonce.
 * @param[out] p_output : Reply storage including the status byte.
 * @return SOIP response status.
 */
static ota_status_t OTAManager_Select(
                                    const ota_frame_t * const           p_frame,
                                    uint8_t           * const          p_output
                                                                              )
{
    /********** 1. Resolve the linked application *********/
    const flash_slot_t running = FlashPartition_RunningSlot();
    const flash_slot_t inactive = FlashPartition_InactiveSlot(running);
    const flash_partition_t * const p_target =
        FlashPartition_GetInfo(FLASH_CORE_CM7, inactive);
    if ((FLASH_SLOT_INVALID == running) || (NULL == p_target) ||
        (running == inactive))
    {
        return OTA_STATUS_ERR_STATE;
    }

    eeprom_boot_record_t record = {0};
    if ((0 == EEPROMBootRecord_IsReady()) ||
        (EEPROM_BOOT_RECORD_ERROR == EEPROMBootRecord_Load(&record)))
    {
        return OTA_STATUS_ERR_FLASH;
    }

    /********* 2. Queries never change the session ********/
    if (OTA_CMD_GET_INFO == p_frame->command)
    {
        OTAManager_Info(&p_output[1], running, inactive, p_target->base,
                        &record);
        return OTA_STATUS_OK;
    }

    /******** 3. Protect the confirmed rollback slot ******/
    if (((record.flags & EEPROM_BOOT_RECORD_FLAG_PENDING) != 0U) ||
        (record.active_slot != running))
    {
        return OTA_STATUS_ERR_BUSY;
    }

    /********* 4. Match the host nonce and UID CRC ********/
    const uint32_t mix = OTAManager_ReadWord(p_frame->p_payload) ^
                         HAL_GetUIDw0() ^ HAL_GetUIDw1() ^ HAL_GetUIDw2();
    uint32_t token = 0U;
    if (CRC_STATUS_OK != CRC_Calculate32IsoHdlc(
            (const uint8_t *)&mix, sizeof(mix), &token))
    {
        return OTA_STATUS_ERR_CRC;
    }
    /* Qt reserves zero for a missing session. Retries use the same nonce. */
    if (0U == token)
    {
        token = UINT32_MAX;
    }
    sg_session = (ota_session_t)
    {
        .state    = OTA_STATE_SESSION,
        .p_target =          p_target,
        .token    =             token,
        .last_ms  =     HAL_GetTick(),
    };
    (void)memcpy(&p_output[1], &token, sizeof(token));
    return OTA_STATUS_OK;
}

/**
 * @brief Close both layers after a hardware failure or invalid image.
 * @param[in] status : SOIP rejection to return to the host.
 * @return Original status after releasing the staged target.
 */
static ota_status_t OTAManager_Fail(const ota_status_t status)
{
    OTAManager_Reset();
    return status;
}

/**
 * @brief Recheck the live partition and shared record before either commit.
 * @param[out] p_record : Latest record, also preserving the CM4 fields.
 * @param[out] p_target : Inactive CM7 slot bound to this session.
 * @return OK only when no trial or rollback image is at risk.
 */
static ota_status_t OTAManager_LoadTarget(
                                    eeprom_boot_record_t * const       p_record,
                                    flash_slot_t         * const       p_target
                                                                              )
{
    const flash_slot_t running = FlashPartition_RunningSlot();
    const flash_slot_t target  = FlashPartition_InactiveSlot(running);
    if ((FLASH_SLOT_INVALID == target) ||
        (sg_session.p_target != FlashPartition_GetInfo(FLASH_CORE_CM7, target)))
    {
        return OTA_STATUS_ERR_STATE;
    }

    if ((0 == EEPROMBootRecord_IsReady()) ||
        (EEPROM_BOOT_RECORD_ERROR == EEPROMBootRecord_Load(p_record)))
    {
        return OTA_STATUS_ERR_FLASH;
    }
    /* Do not race a boot confirmation on either core's shared record. */
    if ((running != p_record->active_slot) ||
        (0U != (p_record->flags & EEPROM_BOOT_RECORD_FLAG_PENDING)) ||
        (0U != (p_record->cm4_flags & EEPROM_BOOT_RECORD_FLAG_CM4_PENDING)))
    {
        return OTA_STATUS_ERR_BUSY;
    }

    *p_target = target;
    return OTA_STATUS_OK;
}

/**
 * @brief Invalidate old image metadata before erasing the inactive slot.
 * @param[in] size : Binary length supplied by Qt in ERASE.
 * @return SOIP status. READY is published only after erase verification.
 */
static ota_status_t OTAManager_Erase(const uint32_t size)
{
    /********* 1. Guard the running and trial slots *******/
    eeprom_boot_record_t record =                {0};
    flash_slot_t         target = FLASH_SLOT_INVALID;
    const ota_status_t guard = OTAManager_LoadTarget(&record, &target);
    if (OTA_STATUS_OK != guard)
    {
        return OTAManager_Fail(guard);
    }

    /********** 2. Validate before changing EEPROM ********/
    const firmware_image_t image =
    {
        .core       = FLASH_CORE_CM7,
        .slot       =         target,
        .size_bytes =           size,
    };
    const firmware_writer_status_t status =
        FirmwareWriter_Prepare(&image, FlashPartition_RunningSlot());
    if (FIRMWARE_WRITER_ERROR_SIZE == status)
    {
        return OTA_STATUS_ERR_PARAM;
    }
    if (FIRMWARE_WRITER_OK != status)
    {
        return OTAManager_Fail(OTA_STATUS_ERR_STATE);
    }

    /* Skip needless EEPROM writes on a restart after interruption. */
    if ((0U != record.app_size[target]) || (0U != record.app_crc[target]) ||
        (0U != record.app_version[target]))
    {
        if (EEPROM_BOOT_RECORD_OK !=
            EEPROMBootRecord_ClearSlotImage(&record, target))
        {
            return OTAManager_Fail(OTA_STATUS_ERR_FLASH);
        }
    }

    /*********** 3. Erase and verify synchronously ********/
    sg_session.state = OTA_STATE_ERASING;
    if (FIRMWARE_WRITER_OK != FirmwareWriter_Erase())
    {
        return OTAManager_Fail(OTA_STATUS_ERR_FLASH);
    }
    sg_session.size  =            size;
    sg_session.state = OTA_STATE_READY;
    return OTA_STATUS_OK;
}

/**
 * @brief Match ERASE and START_TRANSFER to the same slot and binary.
 * @param[in] p_frame : Token-checked request.
 * @return SOIP status. Lost acknowledgments must not cause a second erase.
 */
static ota_status_t OTAManager_Open(const ota_frame_t * const p_frame)
{
    const bool erase = (OTA_CMD_ERASE == p_frame->command);
    if (erase)
    {
        if ((OTA_STATE_SESSION != sg_session.state) &&
            (OTA_STATE_READY != sg_session.state))
        {
            return OTA_STATUS_ERR_STATE;
        }
    }
    else if ((OTA_STATE_READY != sg_session.state) &&
             ((OTA_STATE_RECEIVING != sg_session.state) ||
              (0U != sg_session.received)))
    {
        return OTA_STATUS_ERR_STATE;
    }

    /* Both commands start with the token, base address and exact size. */
    if (p_frame->payload_bytes != (erase ? 12U : 16U))
    {
        return OTA_STATUS_ERR_PARAM;
    }
    const uint32_t base = OTAManager_ReadWord(&p_frame->p_payload[4]);
    const uint32_t size = OTAManager_ReadWord(&p_frame->p_payload[8]);
    if ((base != sg_session.p_target->base) || (0U == size) ||
        (size > sg_session.p_target->size_bytes) ||
        ((0U != sg_session.size) && (size != sg_session.size)))
    {
        return OTA_STATUS_ERR_PARAM;
    }
    if (erase)
    {
        return (OTA_STATE_READY == sg_session.state) ?
               OTA_STATUS_OK : OTAManager_Erase(size);
    }

    const uint32_t crc = OTAManager_ReadWord(&p_frame->p_payload[12]);
    if (OTA_STATE_RECEIVING == sg_session.state)
    {
        return (sg_session.crc32 == crc) ? OTA_STATUS_OK : OTA_STATUS_ERR_PARAM;
    }
    if (FIRMWARE_WRITER_OK != FirmwareWriter_Start(crc))
    {
        return OTAManager_Fail(OTA_STATUS_ERR_STATE);
    }
    sg_session.crc32 =                 crc;
    sg_session.state = OTA_STATE_RECEIVING;
    return OTA_STATUS_OK;
}

/**
 * @brief Accept a consecutive chunk or verify an exact retransmission.
 * @param[in] p_frame : Token, byte offset and up to one Qt chunk.
 * @return SOIP status. ACK only bytes accepted by the writer.
 */
static ota_status_t OTAManager_Data(const ota_frame_t * const p_frame)
{
    if (OTA_STATE_RECEIVING != sg_session.state)
    {
        return OTA_STATUS_ERR_STATE;
    }
    if (p_frame->payload_bytes <= OTA_DATA_PREFIX_BYTES)
    {
        return OTA_STATUS_ERR_PARAM;
    }

    /******** 1. Reject gaps, overlaps and overflow *******/
    const uint32_t offset = OTAManager_ReadWord(&p_frame->p_payload[4]);
    const uint32_t length = p_frame->payload_bytes - OTA_DATA_PREFIX_BYTES;
    if ((offset > sg_session.received) || (offset >= sg_session.size) ||
        (0U != (offset % OTA_CHUNK_BYTES)))
    {
        return OTA_STATUS_ERR_PARAM;
    }
    const uint32_t left = sg_session.size - offset;
    if (length != ((left < OTA_CHUNK_BYTES) ? left : OTA_CHUNK_BYTES))
    {
        return OTA_STATUS_ERR_PARAM;
    }

    /********** 2. Never program a Flash word twice *******/
    const uint8_t * const p_data = &p_frame->p_payload[OTA_DATA_PREFIX_BYTES];
    if (offset < sg_session.received)
    {
        const firmware_writer_status_t match =
            FirmwareWriter_Compare(offset, p_data, length);
        if (FIRMWARE_WRITER_ERROR_OFFSET == match)
        {
            return OTA_STATUS_ERR_PARAM;
        }
        return (FIRMWARE_WRITER_OK == match) ?
               OTA_STATUS_OK : OTAManager_Fail(OTA_STATUS_ERR_FLASH);
    }

    /*********** 3. Commit progress before the ACK ********/
    const firmware_writer_status_t status =
        FirmwareWriter_Write(offset, p_data, length);
    if (FIRMWARE_WRITER_OK != status)
    {
        return OTAManager_Fail((FIRMWARE_WRITER_ERROR_VECTORS == status) ?
                               OTA_STATUS_ERR_VERIFY : OTA_STATUS_ERR_FLASH);
    }
    sg_session.received += length;
    return OTA_STATUS_OK;
}

/**
 * @brief Verify the staged image, publish its vectors and request a trial.
 * @param[in] p_frame : Token-checked VERIFY with the host checksum.
 * @return OK after durable commit, including an identical retry.
 */
static ota_status_t OTAManager_Verify(const ota_frame_t * const p_frame)
{
    /*********** 1. Validate before any mutation **********/
    if ((OTA_STATE_READY_VERIFY != sg_session.state) &&
        !OTAManager_Verified())
    {
        return OTA_STATUS_ERR_STATE;
    }
    if (8U != p_frame->payload_bytes)
    {
        return OTA_STATUS_ERR_PARAM;
    }

    const uint32_t crc = OTAManager_ReadWord(&p_frame->p_payload[4]);
    if (OTAManager_Verified())
    {
        /* A retry must neither reprogram Flash nor renew the trial count. */
        return (crc == sg_session.crc32) ? OTA_STATUS_OK :
                                           OTA_STATUS_ERR_VERIFY;
    }
    if (crc != sg_session.crc32)
    {
        return OTAManager_Fail(OTA_STATUS_ERR_VERIFY);
    }

    eeprom_boot_record_t record =                {0};
    flash_slot_t         target = FLASH_SLOT_INVALID;
    const ota_status_t guard = OTAManager_LoadTarget(&record, &target);
    if (OTA_STATUS_OK != guard)
    {
        return OTAManager_Fail(guard);
    }

    /************* 2. Commit the vectors last *************/
    /* Finish hashes the staged head and Flash body, excluding padding. */
    const firmware_writer_status_t status = FirmwareWriter_Finish();
    if (FIRMWARE_WRITER_OK != status)
    {
        return OTAManager_Fail((FIRMWARE_WRITER_ERROR_CRC == status) ?
                               OTA_STATUS_ERR_VERIFY : OTA_STATUS_ERR_FLASH);
    }
    if (FLASH_PARTITION_OK != FlashPartition_CheckSlot(FLASH_CORE_CM7, target))
    {
        return OTAManager_Fail(OTA_STATUS_ERR_VERIFY);
    }

    /********* 3. Keep the confirmed slot unchanged *******/
    /* SetPending verifies the new EEPROM copy before publishing it. */
    if (EEPROM_BOOT_RECORD_OK != EEPROMBootRecord_SetPending(
            &record, target, sg_session.size, crc, OTA_IMAGE_VERSION))
    {
        return OTAManager_Fail(OTA_STATUS_ERR_FLASH);
    }
    sg_session.state = OTA_STATE_VERIFIED;
    return OTA_STATUS_OK;
}

/**
 * @brief Dispatch queries and check the session before transfer commands.
 * @param[in]  p_frame  : Request with a validated payload pointer.
 * @param[out] p_output : Space for the largest successful reply.
 * @return SOIP response status.
 */
static ota_status_t OTAManager_Dispatch(
                                    const ota_frame_t * const           p_frame,
                                    uint8_t           * const          p_output
                                                                              )
{
    const uint16_t length = p_frame->payload_bytes;
    /* SOIP 0x04..0x08 and ABORT all carry the token at offset zero. */
    if (((p_frame->command >= OTA_CMD_ERASE) &&
         (p_frame->command <= OTA_CMD_VERIFY)) ||
        (OTA_CMD_ABORT == p_frame->command))
    {
        if (length < OTA_TOKEN_BYTES)
        {
            return OTA_STATUS_ERR_PARAM;
        }
        if ((OTA_STATE_IDLE == sg_session.state) ||
            (sg_session.token != OTAManager_ReadWord(p_frame->p_payload)))
        {
            return OTA_STATUS_ERR_SESSION;
        }
    }

    switch (p_frame->command)
    {
        case OTA_CMD_PING:
            return OTA_STATUS_OK;

        case OTA_CMD_GET_INFO:
            /* Legacy hosts omit the core. Qt sends 0 for CM7, 1 for CM4. */
            if ((length > 1U) || ((1U == length) &&
                                  (0U != p_frame->p_payload[0])))
            {
                return OTA_STATUS_ERR_PARAM;
            }
            return OTAManager_Select(p_frame, p_output);

        case OTA_CMD_BEGIN_SESSION:
            if (OTA_TOKEN_BYTES != length)
            {
                return OTA_STATUS_ERR_PARAM;
            }
            if ((OTA_STATE_IDLE != sg_session.state) &&
                (OTA_STATE_SESSION != sg_session.state))
            {
                return OTA_STATUS_ERR_BUSY;
            }
            return OTAManager_Select(p_frame, p_output);

        case OTA_CMD_ERASE:
        case OTA_CMD_START_TRANSFER:
            return OTAManager_Open(p_frame);

        case OTA_CMD_DATA:
            return OTAManager_Data(p_frame);

        case OTA_CMD_END_TRANSFER:
            if (OTA_TOKEN_BYTES != length)
            {
                return OTA_STATUS_ERR_PARAM;
            }
            if (((OTA_STATE_RECEIVING != sg_session.state) &&
                 (OTA_STATE_READY_VERIFY != sg_session.state)) ||
                (sg_session.received != sg_session.size))
            {
                return OTA_STATUS_ERR_STATE;
            }
            /* Leave the initial vectors staged until VERIFY succeeds. */
            sg_session.state = OTA_STATE_READY_VERIFY;
            return OTA_STATUS_OK;

        case OTA_CMD_VERIFY:
            return OTAManager_Verify(p_frame);

        case OTA_CMD_ABORT:
            if (OTAManager_Verified())
            {
                return OTA_STATUS_ERR_STATE;
            }
            if (OTA_TOKEN_BYTES != length)
            {
                return OTA_STATUS_ERR_PARAM;
            }
            OTAManager_Reset();
            return OTA_STATUS_OK;

        case OTA_CMD_RESET:
            /* Qt sends RESET without a token after successful verification. */
            if (0U != length)
            {
                return OTA_STATUS_ERR_PARAM;
            }
            return OTAManager_Verified() ? OTA_STATUS_OK : OTA_STATUS_ERR_STATE;

        default:
            return OTA_STATUS_ERR_CMD;
    }
}

/**
 * @brief Reserve the response before allowing any state change.
 * @param[in]  p_frame  : Complete, CRC-checked SOIP request.
 * @param[out] p_output : Reply payload beginning with the status byte.
 * @param[in]  capacity : Writable payload bytes.
 * @return Reply length, or zero if no reply can be emitted.
 */
uint16_t OTAManager_Handle(
                                    const ota_frame_t * const           p_frame,
                                    uint8_t           * const          p_output,
                                    const size_t                       capacity
                                                                              )
{
    if ((NULL == p_frame) || (NULL == p_output) ||
        (0U != (p_frame->command & OTA_RESPONSE_MASK)) ||
        (p_frame->payload_bytes > OTA_MAX_PAYLOAD_BYTES) ||
        ((0U != p_frame->payload_bytes) && (NULL == p_frame->p_payload)))
    {
        return 0U;
    }

    uint16_t length = 1U;
    if (OTA_CMD_GET_INFO == p_frame->command)
    {
        length = OTA_INFO_BYTES;
    }
    else if (OTA_CMD_BEGIN_SESSION == p_frame->command)
    {
        length += OTA_TOKEN_BYTES;
    }
    if (length > capacity)
    {
        return 0U;
    }

    OTAManager_Poll();
    const ota_status_t status = OTAManager_Dispatch(p_frame, p_output);
    /* Queries and rejected frames must not keep a stalled transfer alive. */
    if ((OTA_STATUS_OK == status) && (p_frame->command >= OTA_CMD_ERASE) &&
        (p_frame->command <= OTA_CMD_END_TRANSFER))
    {
        sg_session.last_ms = HAL_GetTick();
    }
    p_output[0] = (uint8_t)status;
    return (OTA_STATUS_OK == status) ? length : 1U;
}

/**************************** Function Definitions ****************************/
