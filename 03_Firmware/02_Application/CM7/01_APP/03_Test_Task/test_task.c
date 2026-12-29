/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file test_task.c
 *
 * @par dependencies
 * - test_task.h, stddef.h, stdint.h, string.h
 * - FreeRTOS.h, task.h, SEGGER_RTT.h, debug.h, elog.h, crc.h
 * - main.h, flash_partition_mgr.h, eeprom_partition_mgr.h, cm4_boot_mgr.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Request local CM7 or CM4 A/B trials from RTT without rewriting Flash.
 *
 * Processing flow:
 *
 * Assemble one command at a time. Check the inactive image against the
 * supplied binary length and CRC before saving a pending request. Only
 * reset after the record store has verified its EEPROM write.
 *
 * @version v0.8.6 2026-12-29
 *
 * @note 1 tab == 4 spaces! Use with a local debug probe only. The version is
 *       a decimal uint32_t label. CRC covers the unpadded .bin file.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "test_task.h"            /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"

#include "SEGGER_RTT.h"           /* Middleware                               */
#include "crc.h"
#include "debug.h"
#if DEBUG_LOG_ENABLE
#define LOG_TAG "TEST"
#include "elog.h"
#define TEST_LOG(...) log_i(__VA_ARGS__)
#else
#define TEST_LOG(...) ((void)0)
#endif  /* DEBUG_LOG_ENABLE */

#include "main.h"                 /* CubeMX error handler and CMSIS           */
#include "flash_partition_mgr.h"  /* User modules                             */
#include "eeprom_partition_mgr.h"
#include "cm4_boot_mgr.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define TEST_RTT_CHANNEL   (0U)  /* J-Link terminal input.                    */
#define TEST_POLL_MS      (10U)  /* Delay between input polls.                */
#define TEST_LINE_BYTES   (64U)  /* Includes the terminating zero.            */
#define TEST_FIELD_COUNT   (5U)  /* Upgrade command and four arguments.       */
#define TEST_CRC_DIGITS    (8U)  /* Eight hexadecimal digits after 0x.        */

typedef struct test_image
{
    flash_core_t       core;  /* Processor selected by the command.           */
    flash_slot_t       slot;  /* Destination slot on the selected core.       */
    uint32_t     size_bytes;  /* Actual binary length.                        */
    uint32_t          crc32;  /* Expected CRC-32/ISO-HDLC.                    */
    uint32_t        version;  /* Version for the EEPROM record.               */
} test_image_t;  /* Parsed upgrade request */

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Decode one unsigned decimal number or an eight-digit hex CRC.
 *
 * @param[in]  p_text  : Null-terminated token without a sign.
 * @param[in]  base    : 10 for size and version, 16 for a prefixed CRC.
 * @param[out] p_value : Result, written only on success.
 *
 * @retval 1 Token fits in uint32_t and has the required format.
 * @retval 0 Invalid input or arithmetic overflow.
 */
static int Test_ParseNumber(
                                    const char * const                   p_text,
                                    const uint32_t                         base,
                                    uint32_t * const                    p_value
                                                                               )
{
    if ((NULL == p_text) || (NULL == p_value) || ('\0' == *p_text) ||
        ((10U != base) && (16U != base)))
    {
        return 0;
    }

    const char *p_digit = p_text;
    if (16U == base)
    {
        if ((TEST_CRC_DIGITS + 2U != strlen(p_text)) ||
            ('0' != p_text[0]) || (('x' != p_text[1]) && ('X' != p_text[1])))
        {
            return 0;
        }
        p_digit += 2;
    }

    uint32_t value = 0U;
    while ('\0' != *p_digit)
    {
        const char c = *p_digit++;
        uint32_t digit = 0U;
        if (('0' <= c) && (c <= '9'))
        {
            digit = (uint32_t)(c - '0');
        }
        else if (('a' <= c) && (c <= 'f'))
        {
            digit = (uint32_t)(c - 'a') + 10U;
        }
        else if (('A' <= c) && (c <= 'F'))
        {
            digit = (uint32_t)(c - 'A') + 10U;
        }
        else
        {
            return 0;
        }

        if ((digit >= base) || (value > (UINT32_MAX - digit) / base))
        {
            return 0;
        }
        value = value * base + digit;
    }

    *p_value = value;
    return 1;
}

/**
 * @brief Validate the selected core's vectors and the declared image span.
 *
 * @param[in] p_image : Parsed binary metadata.
 *
 * @retval 1 Vectors, entry point and CRC match the requested image.
 * @retval 0 Invalid metadata or Flash contents.
 */
static int Test_VerifyImage(const test_image_t * const p_image)
{
    if (NULL == p_image)
    {
        return 0;
    }

    /******** 1. Bound all reads to the selected slot *********/
    const flash_partition_t * const p_info =
        FlashPartition_GetInfo(p_image->core, p_image->slot);
    if ((NULL == p_info) || (p_image->size_bytes < 2U * sizeof(uint32_t)) ||
        (p_image->size_bytes > p_info->size_bytes))
    {
        TEST_LOG("Invalid image length.");
        return 0;
    }

    /****** 2. Require the reset entry inside the binary ******/
    const uint32_t * const p_vectors =
        (const uint32_t *)(uintptr_t)p_info->base;
    const uint32_t reset = p_vectors[1];
    if ((FLASH_PARTITION_OK != FlashPartition_CheckVectors(
             p_image->core, p_image->slot, p_vectors[0], reset)) ||
        ((reset - p_info->base) >= p_image->size_bytes))
    {
        TEST_LOG("Invalid vectors or reset entry outside the binary.");
        return 0;
    }

    /******** 3. Exclude any padding after the binary *********/
    uint32_t crc = 0U;
    if (CRC_STATUS_OK != CRC_Calculate32IsoHdlc(
            (const uint8_t *)p_vectors, p_image->size_bytes, &crc))
    {
        TEST_LOG("CRC calculation failed.");
        return 0;
    }
    if (crc != p_image->crc32)
    {
        TEST_LOG("CRC mismatch: got 0x%08lX, expected 0x%08lX.",
                 (unsigned long)crc, (unsigned long)p_image->crc32);
        return 0;
    }
    return 1;
}

/**
 * @brief Arm one CM7 or CM4 trial from the confirmed CM7 application.
 *
 * @param[in] p_image : Metadata of the locally programmed target.
 *
 * @return None. A successful request resets the MCU.
 */
static void Test_Upgrade(const test_image_t * const p_image)
{
    if ((NULL == p_image) ||
        ((FLASH_CORE_CM7 != p_image->core) &&
         (FLASH_CORE_CM4 != p_image->core)))
    {
        return;
    }

    /* The local vector table identifies CM7 only. */
    const flash_slot_t running = FlashPartition_RunningSlot();
    const int cm4 = (FLASH_CORE_CM4 == p_image->core);
    const flash_slot_t current = cm4 ? CM4BootMgr_TargetSlot() : running;
    if ((FLASH_SLOT_INVALID == running) || (FLASH_SLOT_INVALID == current))
    {
        TEST_LOG("Upgrade blocked: unknown boot slot.");
        return;
    }
    if (FlashPartition_InactiveSlot(current) != p_image->slot)
    {
        TEST_LOG("Select the inactive %s slot.", cm4 ? "CM4" : "CM7");
        return;
    }
    if (!Test_VerifyImage(p_image))
    {
        return;
    }

    /* Read after CRC verification. Never replace a pending trial. */
    eeprom_boot_record_t record = {0};
    const eeprom_boot_record_status_t status = EEPROMBootRecord_Load(&record);
    if ((EEPROM_BOOT_RECORD_OK != status) &&
        (EEPROM_BOOT_RECORD_DEFAULTS != status))
    {
        TEST_LOG("Boot record read failed.");
        return;
    }
    if ((running != record.active_slot) ||
        (0U != (record.flags & EEPROM_BOOT_RECORD_FLAG_PENDING)) ||
        (0U != (record.cm4_flags & EEPROM_BOOT_RECORD_FLAG_CM4_PENDING)))
    {
        TEST_LOG("Upgrade blocked: pending trial or unconfirmed CM7 slot.");
        return;
    }

    if (cm4 && (current != record.cm4_active_slot))
    {
        TEST_LOG("Upgrade blocked: CM4 target differs from active slot.");
        return;
    }

    /* Both setters verify the new EEPROM copy before returning success. */
    const eeprom_boot_record_status_t saved = cm4 ?
        EEPROMBootRecord_SetCM4Pending(&record, p_image->slot,
            p_image->size_bytes, p_image->crc32, p_image->version) :
        EEPROMBootRecord_SetPending(&record, p_image->slot,
            p_image->size_bytes, p_image->crc32, p_image->version);
    if (EEPROM_BOOT_RECORD_OK != saved)
    {
        TEST_LOG("Boot record write or verification failed. No reset.");
        return;
    }

    TEST_LOG("Pending %s APP %s, version=%lu. Resetting.", cm4 ? "CM4" : "CM7",
             (FLASH_SLOT_A == p_image->slot) ? "A" : "B",
             (unsigned long)p_image->version);
    NVIC_SystemReset();
}

/**
 * @brief Show both cores' boot state or simulate a CM7 trial failure.
 *
 * @param[in] fail : Nonzero requests a stall in the running trial only.
 *
 * @return None. A simulated failure ends in the hardware watchdog reset.
 *
 * @note The bootloader already charged this trial. Do not change EEPROM.
 */
static void Test_BootState(const int fail)
{
    eeprom_boot_record_t record = {0};
    const eeprom_boot_record_status_t status = EEPROMBootRecord_Load(&record);
    if ((EEPROM_BOOT_RECORD_OK != status) &&
        (EEPROM_BOOT_RECORD_DEFAULTS != status))
    {
        TEST_LOG("Boot record read failed.");
        return;
    }

    const flash_slot_t running = FlashPartition_RunningSlot();
    const int pending =
        (0U != (record.flags & EEPROM_BOOT_RECORD_FLAG_PENDING));
    if (!fail)
    {
#if DEBUG_LOG_ENABLE
        const flash_slot_t target = CM4BootMgr_TargetSlot();
        const int cm4_pending =
            (0U != (record.cm4_flags & EEPROM_BOOT_RECORD_FLAG_CM4_PENDING));
        TEST_LOG("CM7 running=%s active=%s pending=%s trial=%u",
                 (FLASH_SLOT_A == running) ? "A" :
                 (FLASH_SLOT_B == running) ? "B" : "UNKNOWN",
                 (FLASH_SLOT_A == record.active_slot) ? "A" : "B",
                 !pending ? "NONE" :
                 (FLASH_SLOT_A == record.pending_slot) ? "A" : "B",
                 (unsigned int)record.boot_trial);
        TEST_LOG("CM4 target=%s active=%s pending=%s trial=%u",
                 (FLASH_SLOT_A == target) ? "A" :
                 (FLASH_SLOT_B == target) ? "B" : "UNKNOWN",
                 (FLASH_SLOT_A == record.cm4_active_slot) ? "A" : "B",
                 !cm4_pending ? "NONE" :
                 (FLASH_SLOT_A == record.cm4_pending_slot) ? "A" : "B",
                 (unsigned int)record.cm4_boot_trial);
#endif  /* DEBUG_LOG_ENABLE */
        return;
    }

    if (!pending || (0U == record.boot_trial) ||
        (running != record.pending_slot) || (running == record.active_slot))
    {
        TEST_LOG("Fail rejected: no running CM7 trial.");
        return;
    }

    TEST_LOG("Simulating a stalled CM7 trial. Waiting for IWDG1 reset.");
    Error_Handler();
}

/**
 * @brief Split a completed line in place and dispatch exactly one command.
 *
 * @param[in,out] p_line : Writable, null-terminated ASCII command.
 *
 * @return None. Invalid or incomplete commands cannot trigger a reset.
 */
static void Test_Dispatch(char * const p_line)
{
    if (NULL == p_line)
    {
        return;
    }

    /******** 1. Tokenize without global parser state *********/
    char  *p_fields[TEST_FIELD_COUNT] = {NULL};
    char  *p_next                     = p_line;
    size_t count                      =     0U;
    while ('\0' != *p_next)
    {
        p_next += strspn(p_next, " \t");
        if ('\0' == *p_next)
        {
            break;
        }
        if (TEST_FIELD_COUNT == count)
        {
            TEST_LOG("Too many command fields.");
            return;
        }
        p_fields[count++] = p_next;
        p_next += strcspn(p_next, " \t");
        if ('\0' != *p_next)
        {
            *p_next++ = '\0';
        }
    }

    /******** 2. Match exact command names and fields *********/
    if (0U == count)
    {
        return;
    }
    if ((1U == count) && (0 == strcmp(p_fields[0], "status")))
    {
        Test_BootState(0);
        return;
    }
    if ((1U == count) && (0 == strcmp(p_fields[0], "fail")))
    {
        Test_BootState(1);
        return;
    }

    test_image_t image = {0};
    const int cm4 = (0 == strcmp(p_fields[0], "upgrade_cm4"));
    if ((TEST_FIELD_COUNT != count) ||
        (!cm4 && (0 != strcmp(p_fields[0], "upgrade"))) ||
        ((0 != strcmp(p_fields[1], "A")) && (0 != strcmp(p_fields[1], "B"))) ||
        !Test_ParseNumber(p_fields[2], 10U, &image.size_bytes) ||
        !Test_ParseNumber(p_fields[3], 16U, &image.crc32) ||
        !Test_ParseNumber(p_fields[4], 10U, &image.version))
    {
        TEST_LOG("Use: status | fail | (upgrade | upgrade_cm4) "
                 "A|B <bytes> 0x<crc> <version>");
        return;
    }

    image.core = cm4 ? FLASH_CORE_CM4 : FLASH_CORE_CM7;
    image.slot = ('A' == p_fields[1][0]) ? FLASH_SLOT_A : FLASH_SLOT_B;
    Test_Upgrade(&image);
}

/**
 * @brief Consume local dual-core test commands from RTT terminal zero.
 *
 * @param[in] p_argument : Unused FreeRTOS argument. Pass NULL.
 *
 * @return None. The task runs until reset.
 *
 * @note End each command with CR or LF. Use "status" for both cores,
 *       "upgrade" for CM7 or "upgrade_cm4" for CM4 followed by the slot,
 *       length, CRC and version. "fail" applies only to a running CM7 trial.
 */
void Test_TaskEntry(void * const p_argument)
{
    (void)p_argument;

    char   line[TEST_LINE_BYTES]  = {0};
    char   input[TEST_LINE_BYTES] = {0};
    size_t used                   =  0U;
    int    discard                =   0;

    /* SRAM4 survives handoff. Drop stale input before accepting commands. */
    const unsigned int old_bytes =
        SEGGER_RTT_Read(TEST_RTT_CHANNEL, input, sizeof(input));
    if (0U != old_bytes)
    {
        TEST_LOG("Discarded retained RTT input.");
    }
    TEST_LOG("CM7 test ready: status | upgrade | upgrade_cm4 | fail");

    for (;;)
    {
        const unsigned int count =
            SEGGER_RTT_Read(TEST_RTT_CHANNEL, input, sizeof(input));
        for (unsigned int i = 0U; i < count; i++)
        {
            const char c = input[i];
            if (('\r' == c) || ('\n' == c))
            {
                if (discard)
                {
                    TEST_LOG("Rejected invalid or overlong command.");
                }
                else if (0U != used)
                {
                    line[used] = '\0';
                    Test_Dispatch(line);
                }
                used    = 0U;
                discard =  0;
            }
            else if ((used >= sizeof(line) - 1U) ||
                     (('\t' != c) && ((' ' > c) || ('~' < c))))
            {
                /* Reject the whole line, including any valid-looking tail. */
                discard = 1;
            }
            else if (!discard)
            {
                line[used++] = c;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(TEST_POLL_MS));
    }
}
