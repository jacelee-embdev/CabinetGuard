/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file crc.h
 *
 * @par dependencies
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

#ifndef __CRC_H__
#define __CRC_H__

/********************************** Includes **********************************/

#include <stddef.h>               /* C standard library                       */
#include <stdint.h>

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

typedef enum crc_status
{
    CRC_STATUS_OK       =  0,     /* Checksum calculated.                     */
    CRC_STATUS_ARGUMENT = -1,     /* Invalid input or output pointer.         */
} crc_status_t;  /* CRC calculation result */

/********************************** Defines ***********************************/

/********************************* Declaring **********************************/

#ifdef __cplusplus
extern "C" {
#endif  /* __cplusplus */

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
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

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
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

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
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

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
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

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
                                    size_t                               length,
                                    uint32_t * const                      p_crc
                                                                              );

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
                                    size_t                               length,
                                    uint32_t * const                      p_crc
                                                                              );

#ifdef __cplusplus
}
#endif  /* __cplusplus */

/********************************* Declaring **********************************/

#endif  /* __CRC_H__ */
