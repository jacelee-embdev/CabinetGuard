/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_eeprom.h
 *
 * @par dependencies
 * - stddef.h, stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Blocking CM7 access to the on-board BL24C16F EEPROM.
 *
 * Processing flow:
 *
 * Initialize I2C4 with CubeMX, then call EEPROM_Init before reading or
 * writing. Compare each result with BSP_EEPROM_OK. The driver handles page
 * and block boundaries. The caller owns the EEPROM partition layout.
 *
 * @date 2026-12-27
 *
 * @note 1 tab == 4 spaces! CM7 only. Keep the HAL tick running.
 *       Use one caller on bare metal and before scheduler startup.
 *       With EEPROM_RTOS_ENABLE, the first task access creates a static
 *       mutex. Each call holds it through all pages, recovery and retry.
 *       Do not call from an ISR, with interrupts masked or while the
 *       scheduler is suspended. A series of calls is not atomic.
 *
 ******************************************************************************/

#ifndef __BSP_EEPROM_H__
#define __BSP_EEPROM_H__

/********************************** Includes **********************************/

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#ifndef EEPROM_RTOS_ENABLE
#define EEPROM_RTOS_ENABLE (0U)   /* Set to 1 in the FreeRTOS build.          */
#endif  /* EEPROM_RTOS_ENABLE */

#define BSP_EEPROM_DEV_ADDR_BASE (0xA0U)  /* HAL address of block zero.       */
#define BSP_EEPROM_PAGE_SIZE       (16U)  /* Bytes per write page.            */
#define BSP_EEPROM_BLOCK_SIZE     (256U)  /* Bytes per I2C device address.    */
#define BSP_EEPROM_SIZE          (2048U)  /* Total capacity in bytes.         */

typedef enum eeprom_status
{
    BSP_EEPROM_OK               =  0,  /* Success or ready state.             */
    BSP_EEPROM_NOT_READY        = -1,  /* I2C4 or EEPROM not initialized.     */
    BSP_EEPROM_ARGUMENT         = -2,  /* Invalid buffer or zero length.      */
    BSP_EEPROM_RANGE            = -3,  /* Byte range outside the device.      */
    BSP_EEPROM_PROBE_FAILED     = -4,  /* Initial probe failed.               */
    BSP_EEPROM_RECOVERY_FAILED  = -5,  /* Bus recovery failed.                */
    BSP_EEPROM_BUSY             = -6,  /* I2C4 busy on retry.                 */
    BSP_EEPROM_TIMEOUT          = -7,  /* Transfer or ACK poll timed out.     */
    BSP_EEPROM_READ_FAILED      = -8,  /* Read failed on retry.               */
    BSP_EEPROM_WRITE_FAILED     = -9,  /* Write failed on retry.              */
    BSP_EEPROM_CONTEXT          = -10, /* Unsafe calling context.             */
    BSP_EEPROM_MUTEX_CREATE     = -11, /* Failed to create the mutex.         */
    BSP_EEPROM_MUTEX_TAKE       = -12, /* Failed to take the mutex.           */
    BSP_EEPROM_MUTEX_GIVE       = -13, /* Failed to release the mutex.        */
} eeprom_status_t;  /* EEPROM operation result */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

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
eeprom_status_t EEPROM_Init(void);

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
eeprom_status_t EEPROM_IsReady(void);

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
eeprom_status_t EEPROM_Recover(void);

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
                                                                              );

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
                                                                              );

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __BSP_EEPROM_H__ */
