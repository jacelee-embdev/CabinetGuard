/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_eeprom.c
 *
 * @par dependencies
 * - bsp_eeprom.h
 * - stddef.h, stdint.h, stdio.h
 * - stm32h7xx_hal.h
 * - FreeRTOS.h, task.h, semphr.h (FreeRTOS build only)
 * - debug.h, elog.h, i2c.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief BL24C16F blocking read, page write and recovery on CM7 I2C4.
 *
 * Processing flow:
 *
 * Probe the device and validate each request before touching the bus.
 * Select a new device address at each 256-byte block boundary. Split
 * writes into 16-byte pages and poll for completion after each page.
 * Recover the bus and retry the whole request once on transfer failure.
 *
 * @date 2026-12-27
 *
 * @note 1 tab == 4 spaces! Only CM7 owns I2C4. Task calls share one mutex.
 *       Single-caller startup needs neither a mutex nor a second probe.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "bsp_eeprom.h"           /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>
#include <stdio.h>

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#if EEPROM_RTOS_ENABLE
#include "FreeRTOS.h"             /* FreeRTOS kernel                          */
#include "task.h"
#include "semphr.h"
#endif  /* EEPROM_RTOS_ENABLE */

#include "debug.h"                /* Middleware                               */
#if DEBUG_LOG_ENABLE
#define LOG_TAG "EEPROM"          /* EasyLogger module tag.                   */
#include "elog.h"
#endif  /* DEBUG_LOG_ENABLE */

#include "i2c.h"                  /* CubeMX I2C4 handle and initialization    */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#if EEPROM_RTOS_ENABLE
#if (configUSE_MUTEXES != 1) || (configSUPPORT_STATIC_ALLOCATION != 1) || \
    (INCLUDE_xTaskGetSchedulerState != 1) || (INCLUDE_vTaskDelay != 1) || \
    (INCLUDE_vTaskSuspend != 1)
#error "EEPROM requires static mutexes, scheduler state, delay and suspend"
#endif  /* FreeRTOS configuration */

typedef enum eeprom_mutex_state
{
    EEPROM_MUTEX_IDLE = 0,  /* No task is initializing the storage.           */
    EEPROM_MUTEX_CREATING,  /* One task owns the storage during setup.        */
} eeprom_mutex_state_t;  /* Mutex creation state */
#endif  /* EEPROM_RTOS_ENABLE */

#define EEPROM_I2C_TIMEOUT_MS   (200U)  /* Timeout per HAL transfer.          */
#define EEPROM_WRITE_TIMEOUT_MS (200U)  /* Maximum ACK polling time.          */
#define EEPROM_POLL_TIMEOUT_MS    (1U)  /* Timeout per ACK probe.             */
#define EEPROM_PROBE_TRIALS       (3U)  /* Attempts per initial probe.        */
#define EEPROM_RECOVERY_TRIALS    (2U)  /* Peripheral reset attempts.         */

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

#if EEPROM_RTOS_ENABLE
static StaticSemaphore_t sg_mutex_storage;   /* Dedicated mutex memory.       */
static SemaphoreHandle_t sg_p_mutex = NULL;  /* Published once.               */
static eeprom_mutex_state_t sg_mutex_state = EEPROM_MUTEX_IDLE;
#endif  /* EEPROM_RTOS_ENABLE */

/* Only initialization and recovery change the cached readiness state. */
static eeprom_status_t sg_ready_status = BSP_EEPROM_NOT_READY;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

#if DEBUG_LOG_ENABLE
/**
 * @brief Log a failed transaction before recovery clears the I2C state.
 *
 * @param[in] p_stage : Operation that failed.
 * @param[in] address : Byte offset, or zero for a bus-level error.
 * @param[in] status  : HAL result or the ACK polling timeout.
 *
 * @return None.
 *
 * @note Invalid log arguments are ignored.
 */
static void EEPROM_LogI2CError(
                                    const char * const                  p_stage,
                                    const uint16_t                      address,
                                    const HAL_StatusTypeDef              status
                                                                               )
{
    /*********** 1. Validate the log arguments ************/
    if ((NULL == p_stage) || (address >= BSP_EEPROM_SIZE))
    {
        return;
    }

    /********** 2. Report the current I2C4 state **********/
#if EEPROM_RTOS_ENABLE
    if (taskSCHEDULER_NOT_STARTED == xTaskGetSchedulerState())
    {
        printf("EEPROM %s addr=0x%04X hal=%d state=%lu error=0x%08lX\r\n",
               p_stage, (unsigned int)address, (int)status,
               (unsigned long)hi2c4.State, (unsigned long)hi2c4.ErrorCode);
        return;
    }
#endif  /* EEPROM_RTOS_ENABLE */
    log_e("%s addr=0x%04X hal=%d state=%lu error=0x%08lX",
          p_stage, (unsigned int)address, (int)status,
          (unsigned long)hi2c4.State, (unsigned long)hi2c4.ErrorCode);
}
#endif  /* DEBUG_LOG_ENABLE */
#if EEPROM_RTOS_ENABLE
/**
 * @brief Create one static mutex on the first task access.
 *
 * Processing steps:
 * 1. Reserve creation or wait for the task already creating the mutex.
 * 2. Initialize the static storage outside the critical section.
 * 3. Publish the handle or allow a later call to retry creation.
 *
 * @return eeprom_status_t : Mutex availability.
 * @retval BSP_EEPROM_OK           The mutex is available.
 * @retval BSP_EEPROM_MUTEX_CREATE FreeRTOS could not create the mutex.
 *
 * @note Call only from a running CM7 task. The mutex is never deleted.
 */
static eeprom_status_t EEPROM_CreateMutex(void)
{
    /*********** 1. Reserve the static storage ************/
    for (;;)
    {
        taskENTER_CRITICAL();
        if (NULL != sg_p_mutex)
        {
            taskEXIT_CRITICAL();
            return BSP_EEPROM_OK;
        }

        if (EEPROM_MUTEX_IDLE == sg_mutex_state)
        {
            sg_mutex_state = EEPROM_MUTEX_CREATING;
            taskEXIT_CRITICAL();
            break;
        }
        taskEXIT_CRITICAL();

        /* Let a lower-priority creator run before checking again. */
        vTaskDelay(1U);
    }

    /******* 2. Create outside the critical section *******/
    SemaphoreHandle_t const p_mutex =
        xSemaphoreCreateMutexStatic(&sg_mutex_storage);

    /******* 3. Publish the result to waiting tasks *******/
    taskENTER_CRITICAL();
    sg_p_mutex     = p_mutex;
    sg_mutex_state = EEPROM_MUTEX_IDLE;
    taskEXIT_CRITICAL();

    if (NULL == p_mutex)
    {
        return BSP_EEPROM_MUTEX_CREATE;
    }

    return BSP_EEPROM_OK;
}
#endif  /* EEPROM_RTOS_ENABLE */

/**
 * @brief Obtain exclusive access to the cached state and I2C4.
 *
 * Processing steps:
 * 1. Reject interrupt contexts and masked tick interrupts.
 * 2. Allow single-caller startup and reject a suspended scheduler.
 * 3. Ensure the mutex exists and take it before accessing the device.
 *
 * @return eeprom_status_t : Access result.
 * @retval BSP_EEPROM_OK           Exclusive access granted.
 * @retval BSP_EEPROM_CONTEXT      Blocking access is unsafe here.
 * @retval BSP_EEPROM_MUTEX_CREATE Mutex creation failed.
 * @retval BSP_EEPROM_MUTEX_TAKE   Mutex acquisition failed.
 *
 * @note Bare-metal and pre-scheduler calls require a single caller.
 */
static eeprom_status_t EEPROM_Lock(void)
{
    /************ 1. Check the calling context ************/
    if ((0U != __get_IPSR()) || (0U != __get_PRIMASK()) ||
        (0U != __get_BASEPRI()))
    {
        return BSP_EEPROM_CONTEXT;
    }

#if EEPROM_RTOS_ENABLE
    /************ 2. Check the scheduler state ************/
    const BaseType_t state = xTaskGetSchedulerState();
    if (taskSCHEDULER_NOT_STARTED == state)
    {
        return BSP_EEPROM_OK;
    }

    if (taskSCHEDULER_RUNNING != state)
    {
        return BSP_EEPROM_CONTEXT;
    }

    /********* 3. Create once and take the mutex **********/
    const eeprom_status_t status = EEPROM_CreateMutex();
    if (BSP_EEPROM_OK != status)
    {
        return status;
    }

    if (pdTRUE != xSemaphoreTake(sg_p_mutex, portMAX_DELAY))
    {
        return BSP_EEPROM_MUTEX_TAKE;
    }
#endif  /* EEPROM_RTOS_ENABLE */

    return BSP_EEPROM_OK;
}

/**
 * @brief Release exclusive access and propagate the operation result.
 *
 * @param[in] result : Status from the protected operation.
 *
 * @return eeprom_status_t : Original status unless mutex release fails.
 * @retval BSP_EEPROM_MUTEX_GIVE The task could not release the mutex.
 *
 * @note Call once after a successful EEPROM_Lock, including on errors.
 */
static eeprom_status_t EEPROM_Unlock(const eeprom_status_t result)
{
#if EEPROM_RTOS_ENABLE
    /* Before scheduler startup the handle is always NULL. */
    if ((NULL != sg_p_mutex) && (pdTRUE != xSemaphoreGive(sg_p_mutex)))
    {
        return BSP_EEPROM_MUTEX_GIVE;
    }
#endif  /* EEPROM_RTOS_ENABLE */

    return result;
}

/**
 * @brief Probe the BL24C16F on the configured I2C4 bus.
 *
 * Processing steps:
 * 1. Clear the cached state and check the I2C4 handle.
 * 2. Probe block zero and mark the driver ready only after an ACK.
 *
 * @return eeprom_status_t : Initialization result.
 * @retval BSP_EEPROM_OK           The device acknowledged its address.
 * @retval BSP_EEPROM_NOT_READY    The handle does not refer to I2C4.
 * @retval BSP_EEPROM_PROBE_FAILED No probe succeeded.
 *
 * @note The caller owns I2C4 during initialization or recovery.
 */
static eeprom_status_t EEPROM_Probe(void)
{
    /********* 1. Clear readiness and check I2C4 **********/
    sg_ready_status = BSP_EEPROM_NOT_READY;
    if (I2C4 != hi2c4.Instance)
    {
        return BSP_EEPROM_NOT_READY;
    }

    /******* 2. Probe block zero and cache success ********/
    const HAL_StatusTypeDef status = HAL_I2C_IsDeviceReady(
        &hi2c4, BSP_EEPROM_DEV_ADDR_BASE, EEPROM_PROBE_TRIALS,
        EEPROM_I2C_TIMEOUT_MS);
    if (HAL_OK != status)
    {
#if DEBUG_LOG_ENABLE
        EEPROM_LogI2CError("Probe", 0U, status);
#endif  /* DEBUG_LOG_ENABLE */
        return BSP_EEPROM_PROBE_FAILED;
    }

    sg_ready_status = BSP_EEPROM_OK;
    return BSP_EEPROM_OK;
}

/**
 * @brief Reset the dedicated I2C4 peripheral and probe the EEPROM again.
 *
 * Processing steps:
 * 1. Invalidate the cached state and check the I2C4 handle.
 * 2. Deinitialize I2C4, run its CubeMX setup and repeat the probe.
 * 3. Stop on success or after two unsuccessful attempts.
 *
 * @return eeprom_status_t : Recovery result.
 * @retval BSP_EEPROM_OK              The device acknowledged after reset.
 * @retval BSP_EEPROM_NOT_READY       The handle does not refer to I2C4.
 * @retval BSP_EEPROM_RECOVERY_FAILED Both reset or probe attempts failed.
 *
 * @note The caller already owns I2C4. MX_I2C4_Init calls Error_Handler
 *       if peripheral setup fails.
 */
static eeprom_status_t EEPROM_RecoverBus(void)
{
    /********* 1. Clear readiness and check I2C4 **********/
    sg_ready_status = BSP_EEPROM_NOT_READY;
    if (I2C4 != hi2c4.Instance)
    {
        return BSP_EEPROM_NOT_READY;
    }

    /****** 2. Reset the peripheral and probe again *******/
    for (uint32_t i = 0U; i < EEPROM_RECOVERY_TRIALS; i++)
    {
        /*** 2.1 Deinitialize I2C4 ****/
        const HAL_StatusTypeDef status = HAL_I2C_DeInit(&hi2c4);
        if (HAL_OK != status)
        {
#if DEBUG_LOG_ENABLE
            EEPROM_LogI2CError("Deinit", 0U, status);
#endif  /* DEBUG_LOG_ENABLE */
            continue;
        }

        /**** 2.2 Set up and probe ****/
        MX_I2C4_Init();
        const eeprom_status_t result = EEPROM_Probe();
        if (BSP_EEPROM_OK == result)
        {
            return BSP_EEPROM_OK;
        }
    }

    /******* 3. Report exhausted recovery attempts ********/
    return BSP_EEPROM_RECOVERY_FAILED;
}

/**
 * @brief Encode EEPROM address bits A10:A8 in the HAL device address.
 *
 * @param[in] address : Byte offset in the BL24C16F.
 *
 * @return uint16_t : Even address from 0xA0 to 0xAE for a valid offset.
 * @retval 0 The byte offset is outside the EEPROM.
 *
 * @note The HAL supplies the read/write bit. A7:A0 form the word address.
 */
static uint16_t EEPROM_GetDeviceAddress(const uint16_t address)
{
    /********** 1. Check the EEPROM byte offset ***********/
    if (address >= BSP_EEPROM_SIZE)
    {
        return 0U;
    }

    /****** 2. Encode the block in address bits 3:1 *******/
    const uint16_t block = (uint16_t)(address / BSP_EEPROM_BLOCK_SIZE);
    return (uint16_t)(BSP_EEPROM_DEV_ADDR_BASE | (block << 1U));
}

/**
 * @brief Wait for the EEPROM to acknowledge after a page write.
 *
 * Processing steps:
 * 1. Validate the shifted I2C device address.
 * 2. Poll the block just programmed until it acknowledges or times out.
 *
 * @param[in] device : Shifted HAL address used for the preceding write.
 *
 * @return eeprom_status_t : Write completion result.
 * @retval BSP_EEPROM_OK       The block acknowledged its address.
 * @retval BSP_EEPROM_ARGUMENT Invalid shifted device address.
 * @retval BSP_EEPROM_TIMEOUT  No ACK within the write timeout.
 *
 * @note The HAL tick must advance during polling.
 */
static eeprom_status_t EEPROM_WaitForWriteComplete(const uint16_t device)
{
    /******** 1. Check the shifted device address *********/
    const uint16_t last = EEPROM_GetDeviceAddress(BSP_EEPROM_SIZE - 1U);
    if ((device < BSP_EEPROM_DEV_ADDR_BASE) || (device > last) ||
        (0U != (device & 1U)))
    {
        return BSP_EEPROM_ARGUMENT;
    }

    /****** 2. Poll the programmed block for an ACK *******/
    const uint32_t start_ms = HAL_GetTick();

    /* Unsigned elapsed time remains valid across a HAL tick rollover. */
    do
    {
        const HAL_StatusTypeDef status = HAL_I2C_IsDeviceReady(
            &hi2c4, device, 1U, EEPROM_POLL_TIMEOUT_MS);
        if (HAL_OK == status)
        {
            return BSP_EEPROM_OK;
        }
    } while ((HAL_GetTick() - start_ms) < EEPROM_WRITE_TIMEOUT_MS);

    return BSP_EEPROM_TIMEOUT;
}

/**
 * @brief Transfer a byte range through the dedicated I2C4 peripheral.
 *
 * Processing steps:
 * 1. Validate readiness, transfer direction and the entire byte range.
 * 2. Split reads at block boundaries and writes at page boundaries.
 *    On a bus error, recover once and restart at the first byte.
 *
 * @param[in]  address : First byte offset, relative to the EEPROM.
 * @param[out] p_read  : Destination buffer, NULL for a write.
 * @param[in]  p_write : Source buffer, NULL for a read.
 * @param[in]  length  : Positive byte count within the device.
 *
 * @return eeprom_status_t : Transfer or recovery result.
 * @retval BSP_EEPROM_OK              All fragments completed.
 * @retval BSP_EEPROM_NOT_READY       The driver is not ready.
 * @retval BSP_EEPROM_ARGUMENT        Invalid buffer pair or zero length.
 * @retval BSP_EEPROM_RANGE           The range exceeds the device capacity.
 * @retval BSP_EEPROM_RECOVERY_FAILED The bus or device could not recover.
 * @retval BSP_EEPROM_BUSY            The bus was busy on retry.
 * @retval BSP_EEPROM_TIMEOUT         A transfer or ACK poll timed out on retry.
 * @retval BSP_EEPROM_READ_FAILED     The read failed on retry.
 * @retval BSP_EEPROM_WRITE_FAILED    The write failed on retry.
 *
 * @note Exactly one buffer must be supplied. A retry includes every
 *       fragment already transferred, even if it was written successfully.
 */
static eeprom_status_t EEPROM_Transfer(
                                    const uint16_t                      address,
                                    uint8_t       * const                p_read,
                                    const uint8_t * const               p_write,
                                    const size_t                         length
                                                                               )
{
    /********** 1. Validate the complete request **********/
    if (BSP_EEPROM_OK != sg_ready_status)
    {
        return BSP_EEPROM_NOT_READY;
    }

    if (((NULL == p_read) && (NULL == p_write)) ||
        ((NULL != p_read) && (NULL != p_write)) || (0U == length))
    {
        return BSP_EEPROM_ARGUMENT;
    }

    /* Check the offset first so the remaining capacity cannot underflow. */
    if ((address >= BSP_EEPROM_SIZE) ||
        (length > (BSP_EEPROM_SIZE - address)))
    {
        return BSP_EEPROM_RANGE;
    }

    /********* 2. Transfer one fragment at a time *********/
    const size_t boundary = (NULL != p_write) ? BSP_EEPROM_PAGE_SIZE :
                                                BSP_EEPROM_BLOCK_SIZE;

    size_t   offset      = 0U;
    uint32_t retry_count = 0U;

    while (offset < length)
    {
        /*** 2.1 Split at boundary ****/
        /* The page size divides the block size, so writes also stay local. */
        const uint16_t current = (uint16_t)(address + offset);
        const uint16_t device  = EEPROM_GetDeviceAddress(current);
        const uint16_t word    = (uint16_t)(current % BSP_EEPROM_BLOCK_SIZE);
        const size_t   room    = boundary - (current % boundary);
        const size_t   left    = length - offset;
        const uint16_t chunk   = (uint16_t)((left < room) ? left : room);

        if (0U == device)
        {
            return BSP_EEPROM_RANGE;
        }

        /***** 2.2 Read or write ******/
        HAL_StatusTypeDef status = HAL_ERROR;
        if (NULL != p_write)
        {
            /* The HAL transmit API lacks const but only reads the buffer. */
            status = HAL_I2C_Mem_Write(&hi2c4, device, word,
                                       I2C_MEMADD_SIZE_8BIT,
                                       (uint8_t *)&p_write[offset], chunk,
                                       EEPROM_I2C_TIMEOUT_MS);
            if (HAL_OK == status)
            {
                const eeprom_status_t result =
                    EEPROM_WaitForWriteComplete(device);
                if (BSP_EEPROM_TIMEOUT == result)
                {
                    status = HAL_TIMEOUT;
                }
                else if (BSP_EEPROM_OK != result)
                {
                    return result;
                }
            }
        }
        else
        {
            status = HAL_I2C_Mem_Read(&hi2c4, device, word,
                                      I2C_MEMADD_SIZE_8BIT,
                                      &p_read[offset], chunk,
                                      EEPROM_I2C_TIMEOUT_MS);
        }

        /**** 2.3 Check the result ****/
        if (HAL_OK == status)
        {
            offset += chunk;
            continue;
        }

#if DEBUG_LOG_ENABLE
        EEPROM_LogI2CError((NULL != p_write) ? "Write" : "Read",
                           current, status);
#endif  /* DEBUG_LOG_ENABLE */
        if (0U != retry_count)
        {
            if (HAL_BUSY == status)
            {
                return BSP_EEPROM_BUSY;
            }

            if (HAL_TIMEOUT == status)
            {
                return BSP_EEPROM_TIMEOUT;
            }

            return (NULL != p_write) ? BSP_EEPROM_WRITE_FAILED :
                                       BSP_EEPROM_READ_FAILED;
        }

        /**** 2.4 Retry from start ****/
        const eeprom_status_t recovery = EEPROM_RecoverBus();
        if (BSP_EEPROM_OK != recovery)
        {
            return recovery;
        }

        /* The retry budget applies to the entire request. */
        retry_count++;
        offset = 0U;
    }

    return BSP_EEPROM_OK;
}

/**
 * @brief Probe the BL24C16F on the configured I2C4 bus.
 *
 * Processing steps:
 * 1. Clear the cached state and check the I2C4 handle.
 * 2. Probe block zero and mark the driver ready only after an ACK.
 *
 * @return eeprom_status_t : Initialization result.
 * @retval BSP_EEPROM_OK              The device acknowledged its address.
 * @retval BSP_EEPROM_NOT_READY       The handle does not refer to I2C4.
 * @retval BSP_EEPROM_PROBE_FAILED    No probe succeeded.
 * @retval BSP_EEPROM_CONTEXT         Invalid calling context.
 * @retval BSP_EEPROM_MUTEX_CREATE    Mutex creation failed.
 * @retval BSP_EEPROM_MUTEX_TAKE      Mutex acquisition failed.
 * @retval BSP_EEPROM_MUTEX_GIVE      Mutex release failed.
 *
 * @note Call once after MX_I2C4_Init with the HAL tick running.
 *       Starting FreeRTOS does not require another call.
 */
eeprom_status_t EEPROM_Init(void)
{
    /************* 1. Obtain exclusive access *************/
    const eeprom_status_t status = EEPROM_Lock();
    if (BSP_EEPROM_OK != status)
    {
        return status;
    }

    /************ 2. Probe and cache readiness ************/
    return EEPROM_Unlock(EEPROM_Probe());
}

/**
 * @brief Read the cached readiness state without accessing I2C4.
 *
 * @return eeprom_status_t : Cached driver state.
 * @retval BSP_EEPROM_OK              Last initialization or recovery succeeded.
 * @retval BSP_EEPROM_NOT_READY       No valid probe result is cached.
 * @retval BSP_EEPROM_CONTEXT         Invalid calling context.
 * @retval BSP_EEPROM_MUTEX_CREATE    Mutex creation failed.
 * @retval BSP_EEPROM_MUTEX_TAKE      Mutex acquisition failed.
 * @retval BSP_EEPROM_MUTEX_GIVE      Mutex release failed.
 *
 * @note This query does not test device presence or write completion.
 */
eeprom_status_t EEPROM_IsReady(void)
{
    /************* 1. Obtain exclusive access *************/
    const eeprom_status_t status = EEPROM_Lock();
    if (BSP_EEPROM_OK != status)
    {
        return status;
    }

    /************* 2. Return the cached state *************/
    return EEPROM_Unlock(sg_ready_status);
}

/**
 * @brief Reset the dedicated I2C4 peripheral and probe the EEPROM again.
 *
 * Processing steps:
 * 1. Invalidate the cached state and check the I2C4 handle.
 * 2. Deinitialize I2C4, run its CubeMX setup and repeat the probe.
 * 3. Stop on success or after two unsuccessful attempts.
 *
 * @return eeprom_status_t : Recovery result.
 * @retval BSP_EEPROM_OK              The device acknowledged after reset.
 * @retval BSP_EEPROM_NOT_READY       The handle does not refer to I2C4.
 * @retval BSP_EEPROM_RECOVERY_FAILED Both reset or probe attempts failed.
 * @retval BSP_EEPROM_CONTEXT         Invalid calling context.
 * @retval BSP_EEPROM_MUTEX_CREATE    Mutex creation failed.
 * @retval BSP_EEPROM_MUTEX_TAKE      Mutex acquisition failed.
 * @retval BSP_EEPROM_MUTEX_GIVE      Mutex release failed.
 *
 * @note MX_I2C4_Init calls Error_Handler if peripheral setup fails.
 */
eeprom_status_t EEPROM_Recover(void)
{
    /************* 1. Obtain exclusive access *************/
    const eeprom_status_t status = EEPROM_Lock();
    if (BSP_EEPROM_OK != status)
    {
        return status;
    }

    /********* 2. Reset I2C4 and repeat the probe *********/
    return EEPROM_Unlock(EEPROM_RecoverBus());
}

/**
 * @brief Read a byte range across consecutive EEPROM blocks.
 *
 * Processing steps:
 * 1. Check the driver state, buffer and complete byte range.
 * 2. Read up to each 256-byte boundary and update the device address.
 * 3. On a transfer error, recover and retry the entire request once.
 *
 * @param[in]  address : First EEPROM byte offset, 0x0000 through 0x07FF.
 * @param[out] p_data  : Writable buffer with space for length bytes.
 * @param[in]  length  : Positive number of bytes to read.
 *
 * @return eeprom_status_t : Read result.
 * @retval BSP_EEPROM_OK              All fragments completed.
 * @retval BSP_EEPROM_NOT_READY       The driver is not ready.
 * @retval BSP_EEPROM_ARGUMENT        Missing buffer or zero length.
 * @retval BSP_EEPROM_RANGE           The range exceeds the device capacity.
 * @retval BSP_EEPROM_RECOVERY_FAILED The bus or device could not recover.
 * @retval BSP_EEPROM_BUSY            The bus was busy on retry.
 * @retval BSP_EEPROM_TIMEOUT         A transfer timed out on retry.
 * @retval BSP_EEPROM_READ_FAILED     The read failed on retry.
 * @retval BSP_EEPROM_CONTEXT         Invalid calling context.
 * @retval BSP_EEPROM_MUTEX_CREATE    Mutex creation failed.
 * @retval BSP_EEPROM_MUTEX_TAKE      Mutex acquisition failed.
 * @retval BSP_EEPROM_MUTEX_GIVE      Mutex release failed.
 *
 * @note Discard the buffer on error. It may hold only part of the data.
 */
eeprom_status_t EEPROM_Read(
                                    const uint16_t                      address,
                                    uint8_t * const                      p_data,
                                    const size_t                         length
                                                                               )
{
    /************* 1. Obtain exclusive access *************/
    const eeprom_status_t status = EEPROM_Lock();
    if (BSP_EEPROM_OK != status)
    {
        return status;
    }

    /********* 2. Read all blocks under one lock **********/
    return EEPROM_Unlock(EEPROM_Transfer(address, p_data, NULL, length));
}

/**
 * @brief Write bytes without crossing a page in one I2C transaction.
 *
 * Processing steps:
 * 1. Check the driver state, buffer and complete byte range.
 * 2. Write each page fragment and poll the device for completion.
 * 3. On a transfer error, recover and retry the entire request once.
 *
 * @param[in] address : First EEPROM byte offset, 0x0000 through 0x07FF.
 * @param[in] p_data  : Source buffer, stable until the call returns.
 * @param[in] length  : Positive number of bytes to write.
 *
 * @return eeprom_status_t : Write result.
 * @retval BSP_EEPROM_OK              All fragments completed.
 * @retval BSP_EEPROM_NOT_READY       The driver is not ready.
 * @retval BSP_EEPROM_ARGUMENT        Missing buffer or zero length.
 * @retval BSP_EEPROM_RANGE           The range exceeds the device capacity.
 * @retval BSP_EEPROM_RECOVERY_FAILED The bus or device could not recover.
 * @retval BSP_EEPROM_BUSY            The bus was busy on retry.
 * @retval BSP_EEPROM_TIMEOUT         A transfer or ACK poll timed out on retry.
 * @retval BSP_EEPROM_WRITE_FAILED    The write failed on retry.
 * @retval BSP_EEPROM_CONTEXT         Invalid calling context.
 * @retval BSP_EEPROM_MUTEX_CREATE    Mutex creation failed.
 * @retval BSP_EEPROM_MUTEX_TAKE      Mutex acquisition failed.
 * @retval BSP_EEPROM_MUTEX_GIVE      Mutex release failed.
 *
 * @note A retry rewrites earlier pages. There is no readback or rollback.
 *       Verify critical records separately, even after a successful write.
 */
eeprom_status_t EEPROM_Write(
                                    const uint16_t                      address,
                                    const uint8_t * const                p_data,
                                    const size_t                         length
                                                                               )
{
    /************* 1. Obtain exclusive access *************/
    const eeprom_status_t status = EEPROM_Lock();
    if (BSP_EEPROM_OK != status)
    {
        return status;
    }

    /***** 2. Write and poll all pages under one lock *****/
    return EEPROM_Unlock(EEPROM_Transfer(address, NULL, p_data, length));
}

/**************************** Function Definitions ****************************/
