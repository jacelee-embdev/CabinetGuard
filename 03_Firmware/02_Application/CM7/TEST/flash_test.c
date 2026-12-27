/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file flash_test.c
 *
 * @par dependencies
 * - main.h
 * - stddef.h, stdint.h, string.h
 * - crc.h, elog.h
 * - bsp_flash.h, firmware_writer.h, flash_partition.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Run the local update path from CM7 A without switching boot slots.
 *
 * Processing flow:
 *
 * Build App A with FLASH_TEST=1 and back up both Flash banks. Halt at reset.
 * Stage a CM7 B binary in AXI SRAM at 0x24000000 and verify its bytes.
 * Write its exact length at 0x38006004 and CRC-32/ISO-HDLC at 0x38006008.
 * Arm once by writing 0x46545331 to 0x38006000 last, then resume CM7.
 * Compare B with the staged binary after PASS and restore the backup.
 *
 * @version v0.8.3 2026-12-25
 *
 * @note 1 tab == 4 spaces! This test destroys CM7 B. Reserve 384 KiB of
 *       AXI SRAM for the input and keep all other Flash users idle.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "main.h"                 /* Test entry and MCU definitions           */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <string.h>

#define LOG_TAG "FlashTest"       /* EasyLogger tag.                          */
#include "crc.h"                  /* Middleware                               */
#include "elog.h"

#include "bsp_flash.h"            /* User modules                             */
#include "firmware_writer.h"
#include "flash_partition.h"

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#if !defined(CORE_CM7) || !defined(APP_SLOT_A) || !defined(FLASH_TEST) || \
    !FLASH_TEST
#error "Build the Flash regression only for CM7 App A"
#endif  /* CM7 App A test */

#define TEST_COMMAND_ADDR (0x38006000U)    /* SRAM4 command, length and CRC.  */
#define TEST_ARM_KEY      (0x46545331U)    /* Consumed once before testing.   */
#define TEST_BUFFER_ADDR  (0x24000000U)    /* AXI SRAM input.                 */
#define TEST_CHUNK_BYTES  (1024U)          /* Normal packet size.             */
#define TEST_VECTOR_BYTES ((16U + WAKEUP_PIN_IRQn + 1U) * sizeof(uint32_t))
#define TEST_LARGE_BYTES  (0x5FFFFU)       /* Slot size minus one byte.       */

_Static_assert(FLASH_CM7_APP_B_BASE == 0x080A0000U, "Check slot B");
_Static_assert(FLASH_PARTITION_SLOT_BYTES == TEST_LARGE_BYTES + 1U,
               "Check the test slot capacity");
_Static_assert(0U == FLASH_PARTITION_SLOT_BYTES % TEST_CHUNK_BYTES,
               "Readback must end at the slot boundary");

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static uint8_t * const sg_p_input = (uint8_t *)TEST_BUFFER_ADDR;
static uint8_t sg_readback[TEST_CHUNK_BYTES];

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Check the three CRC variants against the ASCII check sequence.
 *
 * @return int : Test result.
 * @retval 1 All three check values match.
 * @retval 0 A CRC operation failed or returned a different checksum.
 */
static int FlashTest_Crc(void)
{
    /*********** 1. Check both CRC-16 variants ************/
    const uint8_t data[] = "123456789";
    const size_t length = sizeof(data) - 1U;
    uint16_t crc16 = 0U;
    if ((CRC_STATUS_OK != CRC_Calculate16CcittFalse(data, length, &crc16)) ||
        (0x29B1U != crc16) ||
        (CRC_STATUS_OK != CRC_Calculate16Modbus(data, length, &crc16)) ||
        (0x4B37U != crc16))
    {
        return 0;
    }

    /************ 2. Check incremental CRC-32 *************/
    uint32_t crc32 = 0U;
    return (CRC_STATUS_OK == CRC_Calculate32IsoHdlc(data, 4U, &crc32)) &&
           (CRC_STATUS_OK == CRC_Update32IsoHdlc(&data[4], length - 4U,
                                                &crc32)) &&
           (0xCBF43926U == crc32);
}

/**
 * @brief Compare slot B with the staged payload and erased remainder.
 *
 * @param[in] size : Expected payload bytes. Zero checks the entire slot for
 *                   erasure.
 *
 * @return int : Test result.
 * @retval 1 Each payload byte matches and the remaining bytes are erased.
 * @retval 0 Invalid size, Flash read failure or mismatched byte.
 */
static int FlashTest_Compare(const uint32_t size)
{
    /********* 1. Check the expected payload size *********/
    if (size > FLASH_PARTITION_SLOT_BYTES)
    {
        return 0;
    }

    /********** 2. Compare every block of slot B **********/
    for (uint32_t i = 0U; i < FLASH_PARTITION_SLOT_BYTES; i += TEST_CHUNK_BYTES)
    {
        /****** 2.1 Read a block ******/
        if (BSP_FLASH_OK != Flash_Read(FLASH_CM7_APP_B_BASE + i, sg_readback,
                                       TEST_CHUNK_BYTES))
        {
            return 0;
        }

        /***** 2.2 Compare bytes ******/
        for (uint32_t j = 0U; j < TEST_CHUNK_BYTES; ++j)
        {
            const uint8_t expected = (i + j < size) ? sg_p_input[i + j] : 0xFFU;
            if (expected != sg_readback[j])
            {
                log_e("Mismatch at B + %08X", (unsigned)(i + j));
                return 0;
            }
        }
    }
    return 1;
}

/**
 * @brief Check that the first Flash word of CM7 B is still erased.
 *
 * @return int : Test result.
 * @retval 1 All 32 bytes are erased.
 * @retval 0 The read failed or at least one byte is programmed.
 */
static int FlashTest_BlankHead(void)
{
    /************ 1. Read the first Flash word ************/
    if (BSP_FLASH_OK != Flash_Read(FLASH_CM7_APP_B_BASE, sg_readback,
                                   BSP_FLASH_WORD_BYTES))
    {
        return 0;
    }

    /************ 2. Check all bytes for 0xFF *************/
    for (uint32_t i = 0U; i < BSP_FLASH_WORD_BYTES; ++i)
    {
        if (0xFFU != sg_readback[i])
        {
            return 0;
        }
    }
    return 1;
}

/**
 * @brief Reject unsafe targets without starting a write session.
 *
 * @return int : Test result.
 * @retval 1 Every unsafe request was rejected and the writer stayed idle.
 * @retval 0 A guard returned an unexpected result.
 */
static int FlashTest_Guards(void)
{
    /********* 1. Reject active and invalid slots *********/
    firmware_image_t probe =
    {
        FLASH_CORE_CM7, FLASH_SLOT_A, TEST_CHUNK_BYTES, 0U
    };
    if (FIRMWARE_WRITER_ERROR_PROTECTED !=
        FirmwareWriter_Begin(&probe, FLASH_SLOT_A))
    {
        return 0;
    }
    probe.slot = FLASH_SLOT_INVALID;
    if (FIRMWARE_WRITER_ERROR_ARGUMENT !=
        FirmwareWriter_Begin(&probe, FLASH_SLOT_A))
    {
        return 0;
    }

    /****** 2. Reject unknown and oversized targets *******/
    probe.slot = FLASH_SLOT_B;
    if (FIRMWARE_WRITER_ERROR_PROTECTED !=
        FirmwareWriter_Begin(&probe, FLASH_SLOT_INVALID))
    {
        return 0;
    }
    probe.size_bytes = FLASH_PARTITION_SLOT_BYTES + 1U;
    return (FIRMWARE_WRITER_ERROR_SIZE ==
            FirmwareWriter_Begin(&probe, FLASH_SLOT_A)) &&
           (FIRMWARE_WRITER_ERROR_STATE == FirmwareWriter_Finish());
}

/**
 * @brief Check invalid vector and checksum handling in separate sessions.
 *
 * @param[in] p_image : Verified CM7 B descriptor for the staged binary.
 *
 * @return int : Test result.
 * @retval 1 Invalid images left the first Flash word erased.
 * @retval 0 An invalid image was accepted or a Flash operation failed.
 */
static int FlashTest_Reject(const firmware_image_t * const p_image)
{
    /******** 1. Corrupt only the reset Thumb bit *********/
    if ((NULL == p_image) ||
        (FIRMWARE_WRITER_OK != FirmwareWriter_Begin(p_image, FLASH_SLOT_A)))
    {
        return 0;
    }
    memcpy(sg_readback, sg_p_input, BSP_FLASH_WORD_BYTES);
    sg_readback[4U] &= 0xFEU;
    if ((FIRMWARE_WRITER_ERROR_VECTORS !=
         FirmwareWriter_Write(0U, sg_readback, BSP_FLASH_WORD_BYTES)) ||
        !FlashTest_BlankHead())
    {
        return 0;
    }

    /****** 2. Reject a complete image with bad CRC *******/
    firmware_image_t bad = *p_image;
    bad.crc32 ^= 1U;
    return (FIRMWARE_WRITER_OK == FirmwareWriter_Begin(&bad, FLASH_SLOT_A)) &&
           (FIRMWARE_WRITER_OK ==
            FirmwareWriter_Write(0U, sg_p_input, bad.size_bytes)) &&
           (FIRMWARE_WRITER_ERROR_CRC == FirmwareWriter_Finish()) &&
           FlashTest_BlankHead();
}

/**
 * @brief Transfer a complete image and check the committed slot contents.
 *
 * @param[in] p_image : CM7 B image using the staged AXI SRAM bytes.
 * @param[in] chunk   : Nonzero packet size in bytes.
 *
 * @return int : Test result.
 * @retval 1 The vectors, binary and erased tail match the expected data.
 * @retval 0 An argument, writer operation or comparison failed.
 */
static int FlashTest_Transfer(
                                    const firmware_image_t * const      p_image,
                                    const uint32_t                        chunk
                                                                               )
{
    /************* 1. Open the inactive slot **************/
    if ((NULL == p_image) || (0U == chunk) ||
        (FIRMWARE_WRITER_OK != FirmwareWriter_Begin(p_image, FLASH_SLOT_A)))
    {
        return 0;
    }

    /*********** 2. Send consecutive fragments ************/
    uint32_t offset = 0U;
    while (offset < p_image->size_bytes)
    {
        const uint32_t left  = p_image->size_bytes - offset;
        const uint32_t count = (left < chunk) ? left : chunk;
        const firmware_writer_status_t result =
            FirmwareWriter_Write(offset, &sg_p_input[offset], count);
        if (FIRMWARE_WRITER_OK != result)
        {
            log_e("Write at %u returned %d", (unsigned)offset, (int)result);
            return 0;
        }
        offset += count;
    }

    /******* 3. Commit and compare the entire slot ********/
    return FlashTest_BlankHead() &&
           (FIRMWARE_WRITER_OK == FirmwareWriter_Finish()) &&
           (FLASH_PARTITION_OK ==
            FlashPartition_CheckSlot(FLASH_CORE_CM7, FLASH_SLOT_B)) &&
           FlashTest_Compare(p_image->size_bytes);
}


/**
 * @brief Stop a partial update after checking length and offset guards.
 *
 * @param[in] p_image : Verified descriptor of the real CM7 B binary.
 *
 * @return int : Test result.
 * @retval 1 The writer is idle and the first Flash word remains erased.
 * @retval 0 A write, guard or abort check failed.
 */
static int FlashTest_Interrupt(const firmware_image_t * const p_image)
{
    /******* 1. Leave a partial Flash word buffered *******/
    const uint32_t sent = 97U;
    if ((NULL == p_image) ||
        (FIRMWARE_WRITER_OK != FirmwareWriter_Begin(p_image, FLASH_SLOT_A)) ||
        (FIRMWARE_WRITER_OK != FirmwareWriter_Write(0U, sg_p_input, sent)))
    {
        return 0;
    }

    /***** 2. Reject duplicate and oversized packets ******/
    if ((FIRMWARE_WRITER_ERROR_OFFSET !=
         FirmwareWriter_Write(0U, sg_p_input, sent)) ||
        (FIRMWARE_WRITER_ERROR_SIZE !=
         FirmwareWriter_Write(sent, sg_p_input, p_image->size_bytes)) ||
        (FIRMWARE_WRITER_ERROR_SIZE != FirmwareWriter_Finish()))
    {
        return 0;
    }

    /****** 3. Cancel without committing the vectors ******/
    FirmwareWriter_Abort();
    return (FIRMWARE_WRITER_ERROR_STATE == FirmwareWriter_Finish()) &&
           FlashTest_BlankHead();
}

/**
 * @brief Validate the staged image, exercise failure paths and retry.
 *
 * @param[in] size : Byte count of the linked CM7 B binary.
 * @param[in] crc  : Host CRC-32/ISO-HDLC over exactly size bytes.
 *
 * @return int : Test result.
 * @retval 1 All six checks passed and B contains the original binary.
 * @retval 0 Preflight or a test failed. B may be partially programmed.
 */
static int FlashTest_Execute(
                                    const uint32_t                         size,
                                    const uint32_t                          crc
                                                                               )
{
    /******* 1. Verify CRCs and the debugger input ********/
    const flash_slot_t running = FlashPartition_RunningSlot();
    const flash_slot_t target  = FlashPartition_InactiveSlot(running);
    if ((FLASH_SLOT_A != running) || (FLASH_SLOT_B != target) ||
        (FLASH_CM7_APP_A_BASE != SCB->VTOR) ||
        (size < TEST_VECTOR_BYTES + sizeof(uint16_t)) ||
        (size >= TEST_LARGE_BYTES) || !FlashTest_Crc())
    {
        log_e("FAIL 1: execution context, length or CRC check values");
        return 0;
    }
    uint32_t vectors[2] = {0U};
    uint32_t actual = 0U;
    memcpy(vectors, sg_p_input, sizeof(vectors));
    if ((FLASH_PARTITION_OK != FlashPartition_CheckVectors(
         FLASH_CORE_CM7, target, vectors[0U], vectors[1U])) ||
        ((vectors[1U] - FLASH_CM7_APP_B_BASE) >= size) ||
        (CRC_STATUS_OK != CRC_Calculate32IsoHdlc(sg_p_input, size, &actual)) ||
        (crc != actual))
    {
        log_e("FAIL 1: staged vectors or CRC");
        return 0;
    }
    log_i("PASS 1: CRC16 x2, CRC32 and staged CM7 B");

    /******* 2. Check partition and size protection *******/
    if (!FlashTest_Guards())
    {
        log_e("FAIL 2: target protection");
        return 0;
    }
    log_i("PASS 2: active, invalid and oversized targets rejected");

    /******* 3. Reject corrupt images before commit *******/
    const firmware_image_t image = {FLASH_CORE_CM7, target, size, crc};
    if (!FlashTest_Reject(&image))
    {
        log_e("FAIL 3: corrupt image handling");
        return 0;
    }
    log_i("PASS 3: invalid vectors and bad CRC kept B head erased");

    /***** 4. Cross both boundaries with odd packets ******/
    firmware_image_t large = image;
    large.size_bytes = TEST_LARGE_BYTES;
    /* Keep the linked binary intact for the final retry. */
    for (uint32_t i = size; i < large.size_bytes; ++i)
    {
        sg_p_input[i] = (uint8_t)((i * 37U) ^ (i >> 8U) ^ (i >> 16U) ^ 0x5AU);
    }
    if ((CRC_STATUS_OK != CRC_Calculate32IsoHdlc(sg_p_input, large.size_bytes,
                                                 &large.crc32)) ||
        !FlashTest_Transfer(&large, 1001U))
    {
        log_e("FAIL 4: cross-sector write or padding");
        return 0;
    }
    log_i("PASS 4: %u bytes, CRC32 %08X, erased tail",
          (unsigned)large.size_bytes, (unsigned)large.crc32);

    /********* 5. Interrupt a partial real image **********/
    if (!FlashTest_Interrupt(&image))
    {
        log_e("FAIL 5: interrupted transfer");
        return 0;
    }
    log_i("PASS 5: packet guards and abort, B head erased");

    /******* 6. Restart from byte zero and verify B *******/
    if (!FlashTest_Transfer(&image, TEST_CHUNK_BYTES))
    {
        log_e("FAIL 6: retry or readback");
        return 0;
    }
    log_i("PASS 6: CM7 B retry, %u bytes, CRC32 %08X, full slot verified",
          (unsigned)size, (unsigned)crc);
    return 1;
}

/**
 * @brief Run one debugger-armed regression before the scheduler starts.
 *
 * @return None. EasyLogger reports each result and the first failure.
 *
 * @note Back up Flash first. The test erases all three CM7 B sectors.
 */
void FlashTest_Run(void)
{
    /****** 1. Consume one request before any erase *******/
    volatile uint32_t * const p_control =
        (volatile uint32_t *)TEST_COMMAND_ADDR;
    const uint32_t command = p_control[0U];
    const uint32_t size    = p_control[1U];
    const uint32_t crc     = p_control[2U];
    if (TEST_ARM_KEY == command)
    {
        p_control[0U] = 0U;
        __DSB();
    }

    /******** 2. Allow logging and tick interrupts ********/
    const uint32_t basepri = __get_BASEPRI();
    __set_BASEPRI(0U);
    __ISB();
    if (TEST_ARM_KEY != command)
    {
        log_i("Disarmed, no Flash operation");
    }
    else if (!FlashTest_Execute(size, crc))
    {
        FirmwareWriter_Abort();
        log_e("Flash suite stopped");
    }

    /******** 3. Restore the caller priority mask *********/
    __set_BASEPRI(basepri);
    __ISB();
}

/**************************** Function Definitions ****************************/
