/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file crc.c
 *
 * @par dependencies
 * - crc.h
 * - stddef.h, stdint.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Portable CRC-16/CCITT-FALSE, CRC-16/MODBUS and CRC-32/ISO-HDLC.
 *
 * Processing flow:
 *
 * Calculate a checksum over a whole buffer or just the first fragment.
 * Pass that result to the matching Update function for each later fragment.
 * Every successful call stores the checksum of the complete prefix.
 * Each stream owns its checksum. No global state or peripheral is used.
 *
 * @version v0.8.3 2026-12-25
 *
 * @note 1 tab == 4 spaces! Results are integers in native byte order.
 *       The protocol layer decides how to serialize them.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "crc.h"                  /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define CRC_CCITT_FALSE_POLY (0x1021U)      /* MSB first.                     */
#define CRC_MODBUS_POLY      (0xA001U)      /* Reflected 0x8005.              */
#define CRC_ISO_HDLC_POLY    (0xEDB88320U)  /* Reflected 0x04C11DB7.          */

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Calculate CRC-16/CCITT-FALSE over one byte buffer.
 *
 * @param[in]  p_data : Input bytes in message order.
 * @param[in]  length : Number of bytes to process.
 * @param[out] p_crc  : Receives the checksum on success.
 *
 * @return crc_status_t : Calculation result.
 * @retval CRC_STATUS_OK       The checksum is available in *p_crc.
 * @retval CRC_STATUS_ARGUMENT Missing output or nonempty input with no data
 *                             pointer.
 *
 * @note A zero length permits NULL data and returns 0xFFFF. Invalid arguments
 *       leave the output unchanged.
 * @note The ASCII sequence "123456789" yields 0x29B1.
 */
crc_status_t CRC_Calculate16CcittFalse(
                                    const uint8_t * const                p_data,
                                    const size_t                         length,
                                    uint16_t * const                      p_crc
                                                                               )
{
    /******* 1. Check the buffer and result pointer *******/
    if ((NULL == p_crc) || ((0U != length) && (NULL == p_data)))
    {
        return CRC_STATUS_ARGUMENT;
    }

    /****** 2. Start with the empty message checksum ******/
    uint16_t value = UINT16_MAX;
    const crc_status_t status =
        CRC_Update16CcittFalse(p_data, length, &value);
    if (CRC_STATUS_OK != status)
    {
        return status;
    }

    /********* 3. Publish the completed checksum **********/
    *p_crc = value;
    return CRC_STATUS_OK;
}

/**
 * @brief Extend the CRC-16/CCITT-FALSE checksum with one fragment.
 *
 * @param[in]     p_data : Fragment bytes in input order.
 * @param[in]     length : Number of bytes to append.
 * @param[in,out] p_crc  : Previous checksum on entry, updated checksum on
 *                         success.
 *
 * @return crc_status_t : Calculation result.
 * @retval CRC_STATUS_OK       The checksum is available in *p_crc.
 * @retval CRC_STATUS_ARGUMENT Missing output or nonempty input with no data
 *                             pointer.
 *
 * @note A zero length permits NULL data and leaves the checksum unchanged.
 *       Invalid arguments leave the output unchanged.
 * @note Use the previous result directly. No final XOR is applied.
 */
crc_status_t CRC_Update16CcittFalse(
                                    const uint8_t * const                p_data,
                                    const size_t                         length,
                                    uint16_t * const                      p_crc
                                                                               )
{
    /******* 1. Check the buffer and result pointer *******/
    if ((NULL == p_crc) || ((0U != length) && (NULL == p_data)))
    {
        return CRC_STATUS_ARGUMENT;
    }

    /*********** 2. Load the previous checksum ************/
    uint16_t crc = *p_crc;

    /*********** 3. Process each byte MSB first ***********/
    for (size_t i = 0U; i < length; ++i)
    {
        crc ^= (uint16_t)((uint32_t)p_data[i] << 8U);
        for (uint32_t bit = 0U; bit < 8U; ++bit)
        {
            const uint16_t shifted = (uint16_t)((uint32_t)crc << 1U);
            crc = (0U != (crc & 0x8000U)) ?
                  (uint16_t)(shifted ^ CRC_CCITT_FALSE_POLY) : shifted;
        }
    }

    /*********** 4. Return the updated checksum ***********/
    *p_crc = crc;
    return CRC_STATUS_OK;
}

/**
 * @brief Calculate CRC-16/MODBUS over one byte buffer.
 *
 * @param[in]  p_data : Input bytes in message order.
 * @param[in]  length : Number of bytes to process.
 * @param[out] p_crc  : Receives the checksum on success.
 *
 * @return crc_status_t : Calculation result.
 * @retval CRC_STATUS_OK       The checksum is available in *p_crc.
 * @retval CRC_STATUS_ARGUMENT Missing output or nonempty input with no data
 *                             pointer.
 *
 * @note A zero length permits NULL data and returns 0xFFFF. Invalid arguments
 *       leave the output unchanged.
 * @note The ASCII sequence "123456789" yields 0x4B37.
 */
crc_status_t CRC_Calculate16Modbus(
                                    const uint8_t * const                p_data,
                                    const size_t                         length,
                                    uint16_t * const                      p_crc
                                                                               )
{
    /******* 1. Check the buffer and result pointer *******/
    if ((NULL == p_crc) || ((0U != length) && (NULL == p_data)))
    {
        return CRC_STATUS_ARGUMENT;
    }

    /****** 2. Start with the empty message checksum ******/
    uint16_t value = UINT16_MAX;
    const crc_status_t status =
        CRC_Update16Modbus(p_data, length, &value);
    if (CRC_STATUS_OK != status)
    {
        return status;
    }

    /********* 3. Publish the completed checksum **********/
    *p_crc = value;
    return CRC_STATUS_OK;
}

/**
 * @brief Extend the CRC-16/MODBUS checksum with one fragment.
 *
 * @param[in]     p_data : Fragment bytes in input order.
 * @param[in]     length : Number of bytes to append.
 * @param[in,out] p_crc  : Previous checksum on entry, updated checksum on
 *                         success.
 *
 * @return crc_status_t : Calculation result.
 * @retval CRC_STATUS_OK       The checksum is available in *p_crc.
 * @retval CRC_STATUS_ARGUMENT Missing output or nonempty input with no data
 *                             pointer.
 *
 * @note A zero length permits NULL data and leaves the checksum unchanged.
 *       Invalid arguments leave the output unchanged.
 * @note Use the previous result directly. No final XOR is applied.
 */
crc_status_t CRC_Update16Modbus(
                                    const uint8_t * const                p_data,
                                    const size_t                         length,
                                    uint16_t * const                      p_crc
                                                                               )
{
    /******* 1. Check the buffer and result pointer *******/
    if ((NULL == p_crc) || ((0U != length) && (NULL == p_data)))
    {
        return CRC_STATUS_ARGUMENT;
    }

    /*********** 2. Load the previous checksum ************/
    uint16_t crc = *p_crc;

    /*********** 3. Process each byte LSB first ***********/
    for (size_t i = 0U; i < length; ++i)
    {
        crc = (uint16_t)(crc ^ p_data[i]);
        for (uint32_t bit = 0U; bit < 8U; ++bit)
        {
            const uint16_t shifted = (uint16_t)(crc >> 1U);
            crc = (0U != (crc & 1U)) ?
                  (uint16_t)(shifted ^ CRC_MODBUS_POLY) : shifted;
        }
    }

    /*********** 4. Return the updated checksum ***********/
    *p_crc = crc;
    return CRC_STATUS_OK;
}

/**
 * @brief Calculate CRC-32/ISO-HDLC over one byte buffer.
 *
 * @param[in]  p_data : Input bytes in message order.
 * @param[in]  length : Number of bytes to process.
 * @param[out] p_crc  : Receives the checksum on success.
 *
 * @return crc_status_t : Calculation result.
 * @retval CRC_STATUS_OK       The checksum is available in *p_crc.
 * @retval CRC_STATUS_ARGUMENT Missing output or nonempty input with no data
 *                             pointer.
 *
 * @note A zero length permits NULL data and returns 0x00000000. Invalid
 *       arguments leave the output unchanged.
 * @note The ASCII sequence "123456789" yields 0xCBF43926.
 */
crc_status_t CRC_Calculate32IsoHdlc(
                                    const uint8_t * const                p_data,
                                    const size_t                         length,
                                    uint32_t * const                      p_crc
                                                                               )
{
    /******* 1. Check the buffer and result pointer *******/
    if ((NULL == p_crc) || ((0U != length) && (NULL == p_data)))
    {
        return CRC_STATUS_ARGUMENT;
    }

    /****** 2. Start with the empty message checksum ******/
    uint32_t value = 0U;
    const crc_status_t status =
        CRC_Update32IsoHdlc(p_data, length, &value);
    if (CRC_STATUS_OK != status)
    {
        return status;
    }

    /********* 3. Publish the completed checksum **********/
    *p_crc = value;
    return CRC_STATUS_OK;
}

/**
 * @brief Extend the CRC-32/ISO-HDLC checksum with one fragment.
 *
 * @param[in]     p_data : Fragment bytes in input order.
 * @param[in]     length : Number of bytes to append.
 * @param[in,out] p_crc  : Previous checksum on entry, updated checksum on
 *                         success.
 *
 * @return crc_status_t : Calculation result.
 * @retval CRC_STATUS_OK       The checksum is available in *p_crc.
 * @retval CRC_STATUS_ARGUMENT Missing output or nonempty input with no data
 *                             pointer.
 *
 * @note A zero length permits NULL data and leaves the checksum unchanged.
 *       Invalid arguments leave the output unchanged.
 * @note Use the previous result directly. The function removes and reapplies
 *       the final complement internally.
 */
crc_status_t CRC_Update32IsoHdlc(
                                    const uint8_t * const                p_data,
                                    const size_t                         length,
                                    uint32_t * const                      p_crc
                                                                               )
{
    /******* 1. Check the buffer and result pointer *******/
    if ((NULL == p_crc) || ((0U != length) && (NULL == p_data)))
    {
        return CRC_STATUS_ARGUMENT;
    }

    /********** 2. Recover the raw CRC register ***********/
    uint32_t crc = ~(*p_crc);

    /*********** 3. Process each byte LSB first ***********/
    for (size_t i = 0U; i < length; ++i)
    {
        crc ^= p_data[i];
        for (uint32_t bit = 0U; bit < 8U; ++bit)
        {
            crc = (0U != (crc & 1U)) ? (crc >> 1U) ^ CRC_ISO_HDLC_POLY :
                                       (crc >> 1U);
        }
    }

    /********* 4. Complement the updated register *********/
    *p_crc = ~crc;
    return CRC_STATUS_OK;
}

/**************************** Function Definitions ****************************/
