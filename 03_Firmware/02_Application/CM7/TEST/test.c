/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file test.c
 *
 * @par dependencies
 * - test.h, stddef.h, stdint.h, string.h
 * - stm32h7xx_hal.h, FreeRTOS.h, task.h
 * - elog.h, bsp_eeprom.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Destructive BL24C16F tests for the CM7 application.
 *
 * Processing flow:
 *
 * Run a single startup probe and byte test. Under FreeRTOS, check all
 * blocks, partial writes, rejected requests, bus recovery and task access.
 * The expected image contains generated data only. No backup is taken.
 *
 * @date 2026-12-27
 *
 * @note 1 tab == 4 spaces! Every test boot overwrites the entire EEPROM.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "test.h"                 /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <string.h>

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "FreeRTOS.h"             /* Middleware                               */
#include "task.h"
#define LOG_TAG "EEPROMTest"      /* EasyLogger tag.                          */
#include "elog.h"

#include "bsp_eeprom.h"           /* User modules                             */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#if !defined(CORE_CM7) || !defined(EEPROM_TEST) || !EEPROM_TEST || \
    !EEPROM_RTOS_ENABLE
#error "Build this test only for CM7 with EEPROM_TEST=1 and RTOS support"
#endif  /* CM7 EEPROM test */

#define TEST_STACK_WORDS    (768U)  /* Per task, in StackType_t units.        */
#define TEST_PRIORITY         (3U)  /* Reader runs one level higher.          */
#define TEST_ROUNDS           (8U)  /* Concurrent read and write count.       */
#define TEST_WAIT_MS       (5000U)  /* Wait for the reader result.            */
#define TEST_START (BSP_EEPROM_BLOCK_SIZE - 3U)  /* Unaligned start.          */
#define TEST_BYTES (2U * BSP_EEPROM_PAGE_SIZE)   /* Three page fragments.     */

typedef enum test_status
{
    TEST_OK = 0,  /* All checks passed.                                       */
    TEST_FAILED,  /* Unexpected status or data.                               */
} test_status_t;  /* Test result */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static uint8_t sg_expected[BSP_EEPROM_SIZE];  /* Generated test image.        */
static uint8_t sg_readback[BSP_EEPROM_SIZE];  /* Runner read buffer.          */

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Compare a selected range against the expected image.
 *
 * @param[in] address : First byte to check.
 * @param[in] length  : Number of bytes to compare.
 *
 * @return test_status_t : Verification result.
 * @retval TEST_OK     Every byte matches.
 * @retval TEST_FAILED Invalid range, failed read or data mismatch.
 */
static test_status_t Test_Verify(const uint16_t address, const size_t length)
{
    /******** 1. Check the range and read it back *********/
    if ((address >= BSP_EEPROM_SIZE) || (0U == length) ||
        (length > (BSP_EEPROM_SIZE - address)))
    {
        return TEST_FAILED;
    }

    /* A driver returning success without filling the buffer must fail. */
    for (size_t i = 0U; i < length; i++)
    {
        sg_readback[i] = (uint8_t)~sg_expected[address + i];
    }

    const eeprom_status_t status = EEPROM_Read(address, sg_readback, length);
    if (BSP_EEPROM_OK != status)
    {
        log_e("Read 0x%04X status=%d", (unsigned int)address, (int)status);
        return TEST_FAILED;
    }

    /******** 2. Report the first mismatching byte ********/
    for (size_t i = 0U; i < length; i++)
    {
        if (sg_expected[address + i] != sg_readback[i])
        {
            log_e("Mismatch 0x%04X expected=%02X actual=%02X",
                  (unsigned int)(address + i),
                  (unsigned int)sg_expected[address + i],
                  (unsigned int)sg_readback[i]);
            return TEST_FAILED;
        }
    }

    return TEST_OK;
}

/**
 * @brief Invert a range, write it and check the same range immediately.
 *
 * @param[in] address : Byte offset in the generated image.
 * @param[in] length  : Number of bytes to change.
 *
 * @return test_status_t : Transfer result.
 * @retval TEST_OK     Data written and verified.
 * @retval TEST_FAILED Range, write or verification failed.
 */
static test_status_t Test_Transfer(const uint16_t address, const size_t length)
{
    /***** 1. Validate and change the selected bytes ******/
    if ((address >= BSP_EEPROM_SIZE) || (0U == length) ||
        (length > (BSP_EEPROM_SIZE - address)))
    {
        return TEST_FAILED;
    }

    uint8_t * const p_data = &sg_expected[address];
    for (size_t i = 0U; i < length; i++)
    {
        p_data[i] = (uint8_t)~p_data[i];
    }

    /***** 2. Write and verify without a fixed delay ******/
    const eeprom_status_t status = EEPROM_Write(address, p_data, length);
    if (BSP_EEPROM_OK != status)
    {
        log_e("Write 0x%04X status=%d", (unsigned int)address, (int)status);
        return TEST_FAILED;
    }

    return Test_Verify(address, length);
}

/**
 * @brief Check error codes and ensure rejected calls leave data intact.
 *
 * @return test_status_t : Negative test result.
 * @retval TEST_OK     All invalid calls were rejected as expected.
 * @retval TEST_FAILED Wrong status or changed EEPROM content.
 */
static test_status_t Test_Guards(void)
{
    /**** 1. Reject missing buffers and empty requests ****/
    const uint16_t last = BSP_EEPROM_SIZE - 1U;
    const uint8_t data[2U] = {0x55U, 0xAAU};

    if ((BSP_EEPROM_ARGUMENT != EEPROM_Read(0U, NULL, 1U)) ||
        (BSP_EEPROM_ARGUMENT != EEPROM_Write(0U, NULL, 1U)) ||
        (BSP_EEPROM_ARGUMENT != EEPROM_Read(0U, sg_readback, 0U)) ||
        (BSP_EEPROM_ARGUMENT != EEPROM_Write(0U, data, 0U)))
    {
        log_e("Argument check failed");
        return TEST_FAILED;
    }

    /***** 2. Reject invalid start and end addresses ******/
    if ((BSP_EEPROM_RANGE != EEPROM_Read(BSP_EEPROM_SIZE, sg_readback, 1U)) ||
        (BSP_EEPROM_RANGE != EEPROM_Write(BSP_EEPROM_SIZE, data, 1U)) ||
        (BSP_EEPROM_RANGE != EEPROM_Read(last, sg_readback, 2U)) ||
        (BSP_EEPROM_RANGE != EEPROM_Write(last, data, 2U)))
    {
        log_e("Range check failed");
        return TEST_FAILED;
    }

    /***** 3. Reject calls with scheduling suspended ******/
    vTaskSuspendAll();
    const eeprom_status_t status = EEPROM_IsReady();
    (void)xTaskResumeAll();
    if (BSP_EEPROM_CONTEXT != status)
    {
        log_e("Suspended scheduler status=%d", (int)status);
        return TEST_FAILED;
    }

    return Test_Verify(0U, BSP_EEPROM_SIZE);
}

/**
 * @brief Check that a concurrent read sees one complete write pattern.
 *
 * @param[in] p_argument : Handle of the runner waiting for the result.
 *
 * @return None. Notify the runner and delete this task.
 *
 * @note This reader has higher priority than the writer. The delay lets
 *       the writer start a multi-page transfer before each read.
 */
static void Test_Reader(void * const p_argument)
{
    /******** 1. Validate the notification target *********/
    TaskHandle_t const p_runner = (TaskHandle_t)p_argument;
    if (NULL == p_runner)
    {
        vTaskDelete(NULL);
        return;
    }

    /********** 2. Reject partially updated data **********/
    uint8_t data[TEST_BYTES] = {0U};
    test_status_t result = TEST_OK;
    for (uint32_t i = 0U; i < TEST_ROUNDS; i++)
    {
        vTaskDelay(1U);
        if ((BSP_EEPROM_OK != EEPROM_Read(TEST_START, data, TEST_BYTES)) ||
            ((0x55U != data[0]) && (0xAAU != data[0])))
        {
            result = TEST_FAILED;
            break;
        }

        for (size_t j = 1U; j < TEST_BYTES; j++)
        {
            if (data[j] != data[0])
            {
                result = TEST_FAILED;
                break;
            }
        }

        if (TEST_OK != result)
        {
            break;
        }
    }

    /*********** 3. Return the result and exit ************/
    (void)xTaskNotify(p_runner, (uint32_t)result, eSetValueWithOverwrite);
    vTaskDelete(NULL);
}

/**
 * @brief Race a reader against writes across both page and block edges.
 *
 * @return test_status_t : Concurrency result.
 * @retval TEST_OK     Reads were consistent and the final image matches.
 * @retval TEST_FAILED Setup, transfer, notification or comparison failed.
 */
static test_status_t Test_Concurrent(void)
{
    /******* 1. Seed the range and start the reader *******/
    uint8_t * const p_data = &sg_expected[TEST_START];
    memset(p_data, 0x55, TEST_BYTES);
    if (BSP_EEPROM_OK != EEPROM_Write(TEST_START, p_data, TEST_BYTES))
    {
        log_e("Initial pattern write failed");
        return TEST_FAILED;
    }

    TaskHandle_t const p_runner = xTaskGetCurrentTaskHandle();
    if (pdPASS != xTaskCreate(Test_Reader, "EEReader", TEST_STACK_WORDS,
                              p_runner, TEST_PRIORITY + 1U, NULL))
    {
        log_e("Reader creation failed");
        return TEST_FAILED;
    }

    /***** 2. Alternate two patterns under contention *****/
    test_status_t writer = TEST_OK;
    for (uint32_t i = 0U; i < TEST_ROUNDS; i++)
    {
        if (TEST_OK != Test_Transfer(TEST_START, TEST_BYTES))
        {
            writer = TEST_FAILED;
            break;
        }
    }

    /**** 3. Join the reader and verify adjacent bytes ****/
    uint32_t reader = TEST_FAILED;
    if (pdTRUE != xTaskNotifyWait(0U, UINT32_MAX, &reader,
                                  pdMS_TO_TICKS(TEST_WAIT_MS)))
    {
        log_e("EEPROM suite FAIL waiting for reader");
        /* Keep the notification target alive until the reader exits. */
        (void)xTaskNotifyWait(0U, UINT32_MAX, &reader, portMAX_DELAY);
        return TEST_FAILED;
    }

    if ((TEST_OK != writer) || (TEST_OK != reader))
    {
        log_e("Concurrent transfer failed");
        return TEST_FAILED;
    }

    return Test_Verify(0U, BSP_EEPROM_SIZE);
}

/**
 * @brief Check capacity, boundaries, invalid requests and I2C4 recovery.
 *
 * @return test_status_t : Scheduled test result.
 * @retval TEST_OK     All scheduled tests passed.
 * @retval TEST_FAILED The first failing stage stopped the suite.
 */
static test_status_t Test_Eeprom(void)
{
    /***** 1. Reuse startup state and test every bit ******/
    if (BSP_EEPROM_OK != EEPROM_IsReady())
    {
        log_e("Device not ready after scheduler start");
        return TEST_FAILED;
    }

    /* Give each block a different pattern to catch block aliasing. */
    for (size_t i = 0U; i < BSP_EEPROM_SIZE; i++)
    {
        sg_expected[i] = (uint8_t)((i * 73U) ^ (i / BSP_EEPROM_BLOCK_SIZE));
    }

    if ((TEST_OK != Test_Transfer(0U, BSP_EEPROM_SIZE)) ||
        (TEST_OK != Test_Transfer(0U, BSP_EEPROM_SIZE)))
    {
        return TEST_FAILED;
    }
    log_i("PASS full device and inverse pattern");

    /**** 2. Exercise aligned and unaligned transfers *****/
    if ((TEST_OK != Test_Transfer(BSP_EEPROM_PAGE_SIZE,
                                  BSP_EEPROM_PAGE_SIZE)) ||
        (TEST_OK != Test_Transfer(BSP_EEPROM_PAGE_SIZE - 1U, 2U)) ||
        (TEST_OK != Test_Transfer(BSP_EEPROM_BLOCK_SIZE - 1U, 2U)) ||
        (TEST_OK != Test_Transfer(BSP_EEPROM_SIZE - 1U, 1U)) ||
        (TEST_OK != Test_Verify(0U, BSP_EEPROM_SIZE)))
    {
        log_e("Boundary test failed");
        return TEST_FAILED;
    }
    log_i("PASS page, block and last byte");

    /****** 3. Check rejected requests and recovery *******/
    if (TEST_OK != Test_Guards())
    {
        return TEST_FAILED;
    }
    log_i("PASS argument, range and context checks");

    const eeprom_status_t status = EEPROM_Recover();
    if ((BSP_EEPROM_OK != status) ||
        (BSP_EEPROM_OK != EEPROM_IsReady()) ||
        (TEST_OK != Test_Verify(0U, BSP_EEPROM_SIZE)))
    {
        log_e("Recovery check failed, recover=%d", (int)status);
        return TEST_FAILED;
    }
    log_i("PASS I2C4 recovery and data retention");

    /**** 4. Check concurrent access to the same range ****/
    return Test_Concurrent();
}

/**
 * @brief Run the scheduled checks once and report the final outcome.
 *
 * @param[in] p_argument : Unused task parameter.
 *
 * @return None. Deletes the current task when finished.
 */
static void Test_Task(void * const p_argument)
{
    (void)p_argument;

    if (TEST_OK == Test_Eeprom())
    {
        log_i("PASS concurrent access");
        log_i("EEPROM suite PASS");
    }
    else
    {
        log_e("EEPROM suite FAIL");
    }

    vTaskDelete(NULL);
}

/**
 * @brief Probe the EEPROM once and launch the destructive driver tests.
 *
 * Processing steps:
 * 1. Check the device and the first byte before scheduling.
 * 2. Create the task that runs the remaining tests under FreeRTOS.
 *
 * @return None. EasyLogger reports PASS or FAIL for this boot.
 *
 * @note Call once after I2C4 and logging setup, before scheduler startup.
 *       The test overwrites all 2048 bytes without restoring them.
 */
void Test_Run(void)
{
    /****** 1. Allow the HAL tick during startup I/O ******/
    /* Early FreeRTOS object creation can mask the HAL time base. */
    const uint32_t basepri = __get_BASEPRI();
    __set_BASEPRI(0U);
    __ISB();

    log_i("Destructive EEPROM test, no backup");
    const eeprom_status_t status = EEPROM_Init();
    test_status_t result = TEST_FAILED;
    if ((BSP_EEPROM_OK == status) && (BSP_EEPROM_OK == EEPROM_IsReady()))
    {
        sg_expected[0] = 0x5AU;
        result = Test_Transfer(0U, 1U);
    }

    if (TEST_OK == result)
    {
        log_i("PASS probe and first byte before scheduler start");
    }
    else
    {
        log_e("EEPROM suite FAIL at startup, init=%d", (int)status);
    }

    __set_BASEPRI(basepri);
    __ISB();

    /*** 2. Run remaining checks after scheduler start ****/
    if ((TEST_OK == result) &&
        (pdPASS != xTaskCreate(Test_Task, "EETest", TEST_STACK_WORDS,
                               NULL, TEST_PRIORITY, NULL)))
    {
        log_e("EEPROM suite FAIL creating runner");
    }
}

/**************************** Function Definitions ****************************/
