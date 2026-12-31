/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file test_task.c
 *
 * @par dependencies
 * - test_task.h, stddef.h, string.h, FreeRTOS.h, task.h
 * - SEGGER_RTT.h, debug.h, elog.h, network_task.h
 * - ota_coordinator.h, cm4_hold_ipc.h, cm4_heartbeat_ipc.h, cm4_boot_mgr.h
 * - firmware_writer.h, flash_layout.h, bsp_flash.h, bsp_eeprom.h, crc.h
 * - eeprom_layout.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Handle local CM4 runtime hold tests and W5500 diagnostics over RTT.
 *
 * @version v0.8.9 2026-12-31
 *
 * @note 1 tab == 4 spaces! Only the network task accesses the W5500.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "test_task.h"            /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <string.h>

#include "FreeRTOS.h"             /* RTOS kernel                              */
#include "task.h"

#include "SEGGER_RTT.h"           /* Middleware                               */
#include "debug.h"
#if DEBUG_LOG_ENABLE
#define LOG_TAG "TEST"
#include "elog.h"
#define TEST_LOG(...) log_i(__VA_ARGS__)
#else
#define TEST_LOG(...) ((void)0)
#endif  /* DEBUG_LOG_ENABLE */

#include "network_task.h"         /* User modules                             */
#include "cm4_heartbeat_ipc.h"
#include "cm4_hold_ipc.h"
#include "ota_coordinator.h"
#include "cm4_boot_mgr.h"
#include "firmware_writer.h"
#include "flash_layout.h"
#include "bsp_flash.h"
#include "bsp_eeprom.h"
#include "eeprom_layout.h"
#include "crc.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define TEST_RTT_CHANNEL   (0U)  /* J-Link terminal input.                    */
#define TEST_POLL_MS      (10U)  /* Delay between input polls.                */
#define TEST_LINE_BYTES   (64U)  /* Includes the terminating zero.            */
#define TEST_COMMANDS "w5500 | net | tcp [open|close] | " \
                      "cm4 hold|release|status|test|long|timeout|info|guard"

#define TEST_IMAGE_BYTES (48U * 1024U)  /* Debug-only DTCM staging area. */
#define TEST_CHUNK_BYTES (509U)         /* Exercise partial Flash words. */

#define TEST_HOLD_MS      (3000U)
#define TEST_LONG_MS     (12000U)  /* Exceeds the normal 8 s CM4 deadline. */
#define TEST_MARGIN_MS    (3000U)  /* Allow the RTT task time to release.  */

_Static_assert(TEST_LONG_MS + TEST_MARGIN_MS <= OTA_CM4_MAX_HOLD_MS,
               "Hold tests exceed the coordinator limit");

typedef enum test_hold_state
{
    TEST_HOLD_IDLE,
    TEST_HOLD_MANUAL,
    TEST_HOLD_AUTO,
    TEST_HOLD_LONG,
    TEST_HOLD_TIMEOUT,
    TEST_HOLD_RECOVERY,
    TEST_HOLD_VERIFY,
    TEST_HOLD_FAULT,
} test_hold_state_t;  /* Owned exclusively by the RTT task */

typedef enum test_image_mode
{
    TEST_IMAGE_WRITE,
    TEST_IMAGE_BAD_CRC,
    TEST_IMAGE_ABORT,
} test_image_mode_t;

typedef struct test_image
{
    volatile uint32_t size;  /* Debugger publishes length last. */
    uint32_t crc;
    uint8_t bytes[TEST_IMAGE_BYTES];
} test_image_t;

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static test_hold_state_t sg_hold_state = TEST_HOLD_IDLE;
static TickType_t        sg_started    =             0U;
static uint32_t          sg_heartbeat  =             0U;
static test_image_t sg_test_image;
static uint8_t sg_test_records[EEPROM_USER_BASE_OFFSET];

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/** Only the original owner can release a test hold. */
static void Test_Release(const test_hold_state_t next)
{
    if (!OTACoordinator_End())
    {
        sg_hold_state = TEST_HOLD_FAULT;
        TEST_LOG("CM4 release failed. Watchdog protection active.");
        return;
    }

    sg_hold_state = next;
    TEST_LOG("CM4 release acknowledged. Waiting for heartbeat.");
}

/** Keep the test asynchronous so status and manual release remain usable. */
static void Test_PollHold(void)
{
    if ((TEST_HOLD_IDLE == sg_hold_state) ||
        (TEST_HOLD_FAULT == sg_hold_state))
    {
        return;
    }
    const ota_cm4_state_t state = OTACoordinator_State();
    if (OTA_CM4_FAULT == state)
    {
        sg_hold_state = TEST_HOLD_FAULT;
        TEST_LOG("CM4 coordinator fault. Waiting for IWDG1 reset.");
        return;
    }
    const TickType_t elapsed = xTaskGetTickCount() - sg_started;
    if ((TEST_HOLD_RECOVERY == sg_hold_state) ||
        (TEST_HOLD_VERIFY == sg_hold_state))
    {
        if (OTA_CM4_READY == state)
        {
            TEST_LOG("CM4 heartbeat resumed.%s",
                     (TEST_HOLD_VERIFY == sg_hold_state) ? " Test PASS." : "");
            sg_hold_state = TEST_HOLD_IDLE;
        }
    }
    else if (TEST_HOLD_TIMEOUT != sg_hold_state)
    {
        const uint32_t delay = (TEST_HOLD_LONG == sg_hold_state) ?
                               TEST_LONG_MS : TEST_HOLD_MS;
        if (!CM4HoldIPC_IsHeld() || (sg_heartbeat != CM4HeartbeatIPC_Read()))
        {
            Test_Release(TEST_HOLD_RECOVERY);
            TEST_LOG("CM4 hold failed: ACK lost or heartbeat changed.");
        }
        else if (elapsed >= pdMS_TO_TICKS(delay))
        {
            TEST_LOG("CM4 requesting release after %lu ticks.",
                     (unsigned long)elapsed);
            Test_Release((TEST_HOLD_MANUAL == sg_hold_state) ?
                         TEST_HOLD_RECOVERY : TEST_HOLD_VERIFY);
        }
    }
}

/** Refuse repeated holds until the previous cycle has fully recovered. */
static void Test_Hold(const test_hold_state_t mode)
{
    if ((TEST_HOLD_IDLE != sg_hold_state) || (0U == CM4HeartbeatIPC_Read()))
    {
        TEST_LOG("CM4 not ready or already in a hold cycle.");
        return;
    }

    const uint32_t delay = (TEST_HOLD_LONG == mode) ?
                           TEST_LONG_MS : TEST_HOLD_MS;
    const uint32_t limit = (TEST_HOLD_TIMEOUT == mode) ?
                           TEST_LONG_MS : delay + TEST_MARGIN_MS;
    if (!OTACoordinator_Begin(limit))
    {
        TEST_LOG("CM4 hold refused or handshake failed.");
        return;
    }
    sg_heartbeat  = CM4HeartbeatIPC_Read();
    sg_started    = xTaskGetTickCount();
    sg_hold_state = mode;
    if (TEST_HOLD_TIMEOUT == mode)
    {
        TEST_LOG("CM4 timeout test: IWDG1 reset expected. "
                 "Cancel with cm4 release before %u ms.", limit);
    }
    else
    {
        TEST_LOG("CM4 hold acknowledged. Auto-release in %u ms.", delay);
    }
}

/** Expose staging and read-only boot record snapshots to the debugger. */
static void Test_ImageInfo(void)
{
    const flash_slot_t running = CM4BootMgr_TargetSlot();
    TEST_LOG("CM4 selected=%u, staging=0x%08lX, capacity=%u.",
             (unsigned int)running, (unsigned long)&sg_test_image,
             TEST_IMAGE_BYTES);
    if (BSP_EEPROM_OK == EEPROM_Read(EEPROM_BOOT_RECORD_COPY0_OFFSET,
                                     sg_test_records, sizeof(sg_test_records)))
    {
        TEST_LOG("Boot records snapshot=0x%08lX, bytes=%u.",
                 (unsigned long)sg_test_records,
                 (unsigned int)sizeof(sg_test_records));
    }
    else
    {
        TEST_LOG("Boot record snapshot failed.");
    }
}

/** Negative tests only prepare descriptors. No Flash commands are issued. */
static void Test_ImageGuards(void)
{
    const flash_slot_t running = CM4BootMgr_TargetSlot();
    const flash_slot_t other = FlashPartition_InactiveSlot(running);
    if ((OTA_CM4_READY != OTACoordinator_State()) ||
        (FLASH_SLOT_INVALID == other))
    {
        TEST_LOG("CM4 unavailable for guard checks.");
        return;
    }
    firmware_image_t image = {FLASH_CORE_CM4, other, TEST_IMAGE_BYTES, 0U};
    const firmware_writer_status_t unheld =
        FirmwareWriter_Prepare(&image, running);
    if (FIRMWARE_WRITER_OK == unheld)
    {
        FirmwareWriter_Abort();
    }
    image.slot = running;
    const firmware_writer_status_t active =
        FirmwareWriter_Prepare(&image, running);
    if (FIRMWARE_WRITER_OK == active)
    {
        FirmwareWriter_Abort();
    }
    const bool pass = (FIRMWARE_WRITER_ERROR_PROTECTED == unheld) &&
        (FIRMWARE_WRITER_ERROR_PROTECTED == active) &&
        (FLASH_SLOT_INVALID == FlashPartition_SlotFromAddress(
            FLASH_CORE_CM4, FLASH_CM4_STUB_BASE)) &&
        (FLASH_SLOT_INVALID == FlashPartition_SlotFromAddress(
            FLASH_CORE_CM4, FLASH_CM4_RESERVE_BASE));
    TEST_LOG("CM4 unheld/active/stub/reserve guards: %s.", pass ? "PASS" :
             "FAIL");
}

/** Check the staged image before requesting a hold or changing metadata. */
static bool Test_ImageValid(const firmware_image_t * const p_image)
{
    const flash_partition_t * const p_slot =
        FlashPartition_GetInfo(FLASH_CORE_CM4, p_image->slot);
    if ((NULL == p_slot) || (p_image->size_bytes < 8U) ||
        (p_image->size_bytes > TEST_IMAGE_BYTES) ||
        (p_image->slot != FlashPartition_InactiveSlot(CM4BootMgr_TargetSlot())))
    {
        return false;
    }
    uint32_t vectors[2];
    memcpy(vectors, sg_test_image.bytes, sizeof(vectors));
    uint32_t crc = 0U;
    return (FLASH_PARTITION_OK == FlashPartition_CheckVectors(
                FLASH_CORE_CM4, p_image->slot, vectors[0], vectors[1])) &&
           ((vectors[1] - p_slot->base) < p_image->size_bytes) &&
           (CRC_STATUS_OK == CRC_Calculate32IsoHdlc(
                sg_test_image.bytes, p_image->size_bytes, &crc)) &&
           (crc == p_image->crc32);
}

/** Exercise the normal writer. A failed transfer must leave no reset vector. */
static bool Test_ProgramImage(const firmware_image_t * const p_image,
                              const test_image_mode_t mode)
{
    firmware_writer_status_t status =
        FirmwareWriter_Begin(p_image, CM4BootMgr_TargetSlot());
    uint32_t offset = 0U;
    while ((FIRMWARE_WRITER_OK == status) && (offset < p_image->size_bytes))
    {
        const uint32_t left = p_image->size_bytes - offset;
        const uint32_t count = (left < TEST_CHUNK_BYTES) ?
                               left : TEST_CHUNK_BYTES;
        status = FirmwareWriter_Write(offset, &sg_test_image.bytes[offset],
                                      count);
        offset += count;
        if (TEST_IMAGE_ABORT == mode)
        {
            break;
        }
    }
    if ((FIRMWARE_WRITER_OK == status) && (TEST_IMAGE_ABORT != mode))
    {
        status = FirmwareWriter_Finish();
    }
    FirmwareWriter_Abort();
    TEST_LOG("CM4 writer result=%d, target=%u.", (int)status,
             (unsigned int)p_image->slot);
    if (0U == OTACoordinator_CM4Access(p_image->slot))
    {
        return false;
    }
    if (TEST_IMAGE_WRITE == mode)
    {
        return (FIRMWARE_WRITER_OK == status) &&
               (FLASH_PARTITION_OK ==
                FlashPartition_CheckSlot(FLASH_CORE_CM4, p_image->slot));
    }
    const flash_partition_t * const p_slot =
        FlashPartition_GetInfo(FLASH_CORE_CM4, p_image->slot);
    uint32_t head[2] = {0};
    const firmware_writer_status_t expected = (TEST_IMAGE_ABORT == mode) ?
        FIRMWARE_WRITER_OK : FIRMWARE_WRITER_ERROR_CRC;
    return (status == expected) && (NULL != p_slot) &&
           (BSP_FLASH_OK == Flash_Read(p_slot->base, (uint8_t *)head,
                                       sizeof(head))) &&
           (UINT32_MAX == head[0]) && (UINT32_MAX == head[1]);
}

/** Consume the staged image once. No pending flag or reboot is requested. */
static void Test_ImageRun(const flash_slot_t target,
                          const test_image_mode_t mode)
{
    firmware_image_t image = {FLASH_CORE_CM4, target, sg_test_image.size,
                              sg_test_image.crc};
    sg_test_image.size = 0U;
    if ((TEST_HOLD_IDLE != sg_hold_state) || !Test_ImageValid(&image) ||
        !OTACoordinator_Begin(OTA_CM4_MAX_HOLD_MS))
    {
        TEST_LOG("CM4 image rejected: check slot, vectors, size, CRC, hold.");
        return;
    }
    if (TEST_IMAGE_BAD_CRC == mode)
    {
        image.crc32 ^= 1U;
    }
    const bool pass = Test_ProgramImage(&image, mode);
    Test_Release(pass ? TEST_HOLD_VERIFY : TEST_HOLD_RECOVERY);
    if (!pass)
    {
        TEST_LOG("CM4 image test failed.");
    }
}

/**
 * @brief Match a complete command after normalizing spaces and tabs.
 * @param[in,out] p_line : Writable, null-terminated RTT input.
 */
static void Test_Dispatch(char * const p_line)
{
    static const struct
    {
        const char       *p_name;
        network_command_t command;
    } commands[] =
    {
        {"w5500",     NETWORK_CMD_PROBE },
        {"net",       NETWORK_CMD_INFO  },
        {"tcp",       NETWORK_CMD_STATUS},
        {"tcp open",  NETWORK_CMD_OPEN  },
        {"tcp close", NETWORK_CMD_CLOSE },
    };

    char *p_out = p_line;
    const char *p_in = p_line + strspn(p_line, " \t");
    while ('\0' != *p_in)
    {
        if ((' ' == *p_in) || ('\t' == *p_in))
        {
            p_in += strspn(p_in, " \t");
            if ('\0' == *p_in)
            {
                break;
            }
            *p_out++ = ' ';
        }
        *p_out++ = *p_in++;
    }
    *p_out = '\0';
    if (p_out == p_line)
    {
        return;
    }

    if (0 == strcmp(p_line, "cm4 info"))
    {
        Test_ImageInfo();
        return;
    }
    if (0 == strcmp(p_line, "cm4 guard"))
    {
        Test_ImageGuards();
        return;
    }
    static const struct
    {
        const char *p_command;
        test_image_mode_t mode;
    } images[] =
    {
        {"cm4 write ", TEST_IMAGE_WRITE},
        {"cm4 crc ",   TEST_IMAGE_BAD_CRC},
        {"cm4 abort ", TEST_IMAGE_ABORT},
    };
    for (size_t i = 0U; i < sizeof(images) / sizeof(images[0]); ++i)
    {
        const size_t n = strlen(images[i].p_command);
        if ((0 == strncmp(p_line, images[i].p_command, n)) &&
            (('a' == p_line[n]) || ('b' == p_line[n])) &&
            ('\0' == p_line[n + 1U]))
        {
            Test_ImageRun(('a' == p_line[n]) ? FLASH_SLOT_A : FLASH_SLOT_B,
                          images[i].mode);
            return;
        }
    }
    if (0 == strcmp(p_line, "cm4 hold"))
    {
        Test_Hold(TEST_HOLD_MANUAL);
        return;
    }
    if (0 == strcmp(p_line, "cm4 test"))
    {
        Test_Hold(TEST_HOLD_AUTO);
        return;
    }
    if (0 == strcmp(p_line, "cm4 long"))
    {
        Test_Hold(TEST_HOLD_LONG);
        return;
    }
    if (0 == strcmp(p_line, "cm4 timeout"))
    {
        Test_Hold(TEST_HOLD_TIMEOUT);
        return;
    }
    if (0 == strcmp(p_line, "cm4 release"))
    {
        if ((TEST_HOLD_MANUAL == sg_hold_state) ||
            (TEST_HOLD_AUTO == sg_hold_state) ||
            (TEST_HOLD_LONG == sg_hold_state) ||
            (TEST_HOLD_TIMEOUT == sg_hold_state))
        {
            Test_Release(TEST_HOLD_RECOVERY);
        }
        else
        {
            TEST_LOG("No active CM4 hold.");
        }
        return;
    }
    if (0 == strcmp(p_line, "cm4 status"))
    {
        TEST_LOG("CM4 held=%d coordinator=%u heartbeat=%lu.",
                 (int)CM4HoldIPC_IsHeld(), (unsigned int)OTACoordinator_State(),
                 (unsigned long)CM4HeartbeatIPC_Read());
        return;
    }

    for (size_t i = 0U; i < sizeof(commands) / sizeof(commands[0]); i++)
    {
        if (0 == strcmp(p_line, commands[i].p_name))
        {
            if (!Network_Post(commands[i].command))
            {
                TEST_LOG("Network command queue unavailable or full.");
            }
            return;
        }
    }
    TEST_LOG("Use: " TEST_COMMANDS);
}

/**
 * @brief Read CM4 and W5500 commands from RTT terminal zero.
 * @param[in] p_argument : Unused. Pass NULL.
 * @return None. The task runs until reset.
 * @note Terminate each command with CR or LF.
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
    TEST_LOG("CM7 test ready: " TEST_COMMANDS);

    for (;;)
    {
        Test_PollHold();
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
