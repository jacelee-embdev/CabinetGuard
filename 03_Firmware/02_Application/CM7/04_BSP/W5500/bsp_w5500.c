/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file bsp_w5500.c
 *
 * @par dependencies
 * - bsp_w5500.h, stddef.h, string.h
 * - spi.h, FreeRTOS.h, task.h, wizchip_conf.h, network_config.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Connect WIZnet ioLibrary to CM7 SPI1 using software chip select.
 *
 * Processing flow:
 *
 * Register the bus callbacks, reset the chip and probe VERSIONR.
 * Assign socket memory, read it back and check the ID again.
 * Write static IPv4 registers on request and verify the hardware readback.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Use one CM7 task with the scheduler running.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "bsp_w5500.h"            /* Module header                            */

#include <stddef.h>               /* C standard library                       */
#include <string.h>

#include "spi.h"                  /* CubeMX SPI1 and STM32 HAL                */

#include "FreeRTOS.h"             /* Middleware                               */
#include "task.h"
#include "wizchip_conf.h"

#include "network_config.h"       /* Board network settings                   */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define W5500_CS_PORT       GPIOA         /* PA4, active low.                 */
#define W5500_CS_PIN        GPIO_PIN_4    /* Software chip select.            */
#define W5500_RST_PORT      GPIOB         /* PB7, active low.                 */
#define W5500_RST_PIN       GPIO_PIN_7    /* Hardware reset.                  */
#define W5500_RESET_MS      (2U)          /* Hold reset low.                  */
#define W5500_SETTLE_MS     (50U)         /* Wait after reset release.        */
#define W5500_TIMEOUT_MS    (10U)         /* Limit per SPI transfer.          */
#define W5500_CHUNK_BYTES   (64U)         /* Bound the scratch space.         */
#define W5500_DUMMY_BYTE    (0xFFU)       /* Clock in read data.              */
#define W5500_CHIP_ID       (0x04U)       /* Expected VERSIONR.               */
#define W5500_SOCKET_KIB    (2U)          /* Per socket, per direction.       */

#if (_WIZCHIP_ != W5500) || (_WIZCHIP_IO_MODE_ != _WIZCHIP_IO_MODE_SPI_)
#error "Select W5500 in SPI mode"
#endif

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

/* ioLibrary callbacks cannot return HAL errors. Latch the first failure. */
static w5500_status_t sg_status = BSP_W5500_NOT_READY;
static uint8_t         sg_ready =                  0U;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Check that delays and HAL timeouts can progress in this task.
 *
 * @return BSP_W5500_OK, BSP_W5500_CONTEXT or BSP_W5500_NOT_READY.
 */
static w5500_status_t W5500_CheckBus(void)
{
    if ((0U != __get_IPSR()) || (0U != __get_PRIMASK()) ||
        (0U != __get_BASEPRI()) ||
        (taskSCHEDULER_RUNNING != xTaskGetSchedulerState()))
    {
        return BSP_W5500_CONTEXT;
    }

    if ((SPI1 != hspi1.Instance) || (HAL_SPI_STATE_READY != hspi1.State))
    {
        return BSP_W5500_NOT_READY;
    }
    return BSP_W5500_OK;
}

/**
 * @brief Release the scheduler after CS goes high. IRQs stay enabled.
 */
static void W5500_Resume(void)
{
    /* The return value only reports whether a context switch occurred. */
    (void)xTaskResumeAll();
}

/**
 * @brief Begin one SPI frame, keeping CS low across header and payload.
 */
static void W5500_Select(void)
{
    if (BSP_W5500_OK == sg_status)
    {
        HAL_GPIO_WritePin(W5500_CS_PORT, W5500_CS_PIN, GPIO_PIN_RESET);
    }
}

/**
 * @brief Release CS even if the preceding transfer failed.
 */
static void W5500_Deselect(void)
{
    HAL_GPIO_WritePin(W5500_CS_PORT, W5500_CS_PIN, GPIO_PIN_SET);
}

/**
 * @brief Exchange a byte stream using the full-duplex SPI1 peripheral.
 *
 * @param[in]  p_tx   : Source or NULL to transmit dummy bytes.
 * @param[out] p_rx   : Destination or NULL to discard incoming bytes.
 * @param[in]  length : Number of bytes in the supplied buffer.
 *
 * @note Supply exactly one buffer. Never send a partial frame after an
 *       error. The public operation reports the latched transfer status.
 */
static void W5500_Transfer(
                                    const uint8_t * const                  p_tx,
                                    uint8_t       * const                  p_rx,
                                    const uint16_t                       length
                                                                               )
{
    /**************** 1. Check the request ****************/
    if (BSP_W5500_OK != sg_status)
    {
        return;
    }
    if (((NULL == p_tx) == (NULL == p_rx)) || (0U == length))
    {
        sg_status = BSP_W5500_ARGUMENT;
        return;
    }

    /************* 2. Exchange bounded chunks *************/
    uint8_t  scratch[W5500_CHUNK_BYTES] = {0};
    uint16_t offset                     =  0U;
    if (NULL == p_tx)
    {
        memset(scratch, W5500_DUMMY_BYTE, sizeof(scratch));
    }
    while (offset < length)
    {
        const uint16_t remaining = length - offset;
        const uint16_t count = (remaining > W5500_CHUNK_BYTES)
                                   ? W5500_CHUNK_BYTES : remaining;
        const uint8_t * const p_out = (NULL == p_tx) ? scratch : p_tx + offset;
        uint8_t       * const p_in  = (NULL == p_rx) ? scratch : p_rx + offset;
        const HAL_StatusTypeDef result =
            HAL_SPI_TransmitReceive(&hspi1, p_out, p_in, count,
                                    W5500_TIMEOUT_MS);
        if (HAL_OK != result)
        {
            sg_status = (HAL_TIMEOUT == result) ? BSP_W5500_TIMEOUT
                                                : BSP_W5500_IO;
            return;
        }
        offset += count;
    }
}

/**
 * @brief Read one byte for ioLibrary.
 *
 * @return Received byte, valid only when the transfer succeeds.
 */
static uint8_t W5500_ReadByte(void)
{
    uint8_t value = 0U;
    W5500_Transfer(NULL, &value, 1U);
    return value;
}

/**
 * @brief Write one byte for ioLibrary.
 *
 * @param[in] value : Any eight-bit value.
 */
static void W5500_WriteByte(const uint8_t value)
{
    W5500_Transfer(&value, NULL, 1U);
}

/**
 * @brief Read a contiguous payload under the current chip select.
 *
 * @param[out] p_data : Destination for length bytes.
 * @param[in]  length : Number of bytes to read.
 */
static void W5500_ReadBurst(uint8_t * const p_data, const uint16_t length)
{
    W5500_Transfer(NULL, p_data, length);
}

/**
 * @brief Write a contiguous payload under the current chip select.
 *
 * @param[in] p_data : Source required by the ioLibrary callback signature.
 * @param[in] length : Number of bytes to write.
 */
static void W5500_WriteBurst(uint8_t * const p_data, const uint16_t length)
{
    W5500_Transfer(p_data, NULL, length);
}

/**
 * @brief Allocate and verify 2 KiB of TX and RX memory on each socket.
 *
 * @return BSP_W5500_OK, BSP_W5500_MEMORY or the first SPI error.
 */
static w5500_status_t W5500_ConfigureMemory(void)
{
    uint8_t sizes[_WIZCHIP_SOCK_NUM_] = {0};
    memset(sizes, W5500_SOCKET_KIB, sizeof(sizes));
    const int8_t result = wizchip_init(sizes, sizes);
    if (BSP_W5500_OK != sg_status)
    {
        return sg_status;
    }

    if (0 != result)
    {
        return BSP_W5500_MEMORY;
    }

    for (uint8_t i = 0U; i < _WIZCHIP_SOCK_NUM_; i++)
    {
        const uint8_t tx = getSn_TXBUF_SIZE(i);
        const uint8_t rx = getSn_RXBUF_SIZE(i);
        if (BSP_W5500_OK != sg_status)
        {
            return sg_status;
        }
        if ((W5500_SOCKET_KIB != tx) || (W5500_SOCKET_KIB != rx))
        {
            return BSP_W5500_MEMORY;
        }
    }
    return BSP_W5500_OK;
}

/**
 * @brief Read VERSIONR and preserve an unexpected ID for diagnostics.
 *
 * @param[out] p_version : Required version byte.
 *
 * @return BSP_W5500_OK, BSP_W5500_VERSION or an argument or SPI error.
 */
static w5500_status_t W5500_Probe(uint8_t * const p_version)
{
    if (NULL == p_version)
    {
        return BSP_W5500_ARGUMENT;
    }
    sg_status = BSP_W5500_OK;
    *p_version = getVERSIONR();
    if (BSP_W5500_OK != sg_status)
    {
        return sg_status;
    }
    return (W5500_CHIP_ID == *p_version) ? BSP_W5500_OK : BSP_W5500_VERSION;
}

/**
 * @brief Initialize the W5500 from a single CM7 task.
 *
 * @param[out] p_version : VERSIONR value from the most recent probe.
 *
 * @return BSP_W5500_OK after all checks, otherwise the first failure.
 */
w5500_status_t W5500_Init(uint8_t * const p_version)
{
    /**************** 1. Check the caller *****************/
    if (NULL == p_version)
    {
        return BSP_W5500_ARGUMENT;
    }
    *p_version = 0U;
    w5500_status_t result = W5500_CheckBus();
    if (BSP_W5500_OK != result)
    {
        return result;
    }
    sg_ready = 0U;

    /*************** 2. Bind SPI callbacks ****************/
    reg_wizchip_cris_cbfunc(vTaskSuspendAll, W5500_Resume);
    reg_wizchip_cs_cbfunc(W5500_Select, W5500_Deselect);
    reg_wizchip_spi_cbfunc(W5500_ReadByte, W5500_WriteByte);
    reg_wizchip_spiburst_cbfunc(W5500_ReadBurst, W5500_WriteBurst);

    /***************** 3. Reset the chip ******************/
    W5500_Deselect();
    HAL_GPIO_WritePin(W5500_RST_PORT, W5500_RST_PIN, GPIO_PIN_RESET);
    vTaskDelay(pdMS_TO_TICKS(W5500_RESET_MS) + 1U);
    HAL_GPIO_WritePin(W5500_RST_PORT, W5500_RST_PIN, GPIO_PIN_SET);
    vTaskDelay(pdMS_TO_TICKS(W5500_SETTLE_MS) + 1U);

    /************** 4. Verify and configure ***************/
    result = W5500_Probe(p_version);
    if (BSP_W5500_OK != result)
    {
        return result;
    }
    result = W5500_ConfigureMemory();
    if (BSP_W5500_OK != result)
    {
        return result;
    }
    result = W5500_Probe(p_version);
    if (BSP_W5500_OK == result)
    {
        sg_ready = 1U;
    }
    return result;
}

/**
 * @brief Check the chip ID without disturbing the socket configuration.
 *
 * @param[out] p_version : Required version byte.
 *
 * @return BSP_W5500_OK on success or a negative status on failure.
 */
w5500_status_t W5500_ReadVersion(uint8_t * const p_version)
{
    if (NULL == p_version)
    {
        return BSP_W5500_ARGUMENT;
    }
    *p_version = 0U;
    const w5500_status_t result = W5500_BeginIO();
    return (BSP_W5500_OK == result) ? W5500_Probe(p_version) : result;
}

/**
 * @brief Start a new ioLibrary operation in the single owner task.
 * @return BSP_W5500_OK when the bus and the chip are ready.
 */
w5500_status_t W5500_BeginIO(void)
{
    const w5500_status_t result = W5500_CheckBus();
    if (BSP_W5500_OK != result)
    {
        return result;
    }
    if (0U == sg_ready)
    {
        return BSP_W5500_NOT_READY;
    }
    sg_status = BSP_W5500_OK;
    return sg_status;
}

/**
 * @brief Retrieve the first SPI callback failure without clearing it.
 * @return Current operation status.
 */
w5500_status_t W5500_IOStatus(void)
{
    return sg_status;
}

/**
 * @brief Sample the PHY without blocking on a disconnected cable.
 * @param[out] p_up : Required link flag, valid only on success.
 * @return BSP_W5500_OK for either link state or a negative error.
 */
w5500_status_t W5500_ReadLink(uint8_t * const p_up)
{
    if (NULL == p_up)
    {
        return BSP_W5500_ARGUMENT;
    }
    const w5500_status_t result = W5500_BeginIO();
    if (BSP_W5500_OK != result)
    {
        return result;
    }

    uint8_t link = PHY_LINK_OFF;
    const int8_t status = ctlwizchip(CW_GET_PHYLINK, &link);
    if (BSP_W5500_OK != sg_status)
    {
        return sg_status;
    }
    if (0 != status)
    {
        return BSP_W5500_IO;
    }
    *p_up = (PHY_LINK_ON == link) ? 1U : 0U;
    return BSP_W5500_OK;
}

/**
 * @brief Read IPv4, MAC and PHY registers into one caller-owned snapshot.
 * @param[out] p_info : Required network snapshot.
 * @return BSP_W5500_OK on success or a negative BSP error.
 */
w5500_status_t W5500_ReadNetwork(w5500_network_t * const p_info)
{
    if (NULL == p_info)
    {
        return BSP_W5500_ARGUMENT;
    }
    uint8_t link = 0U;
    const w5500_status_t result = W5500_ReadLink(&link);
    if (BSP_W5500_OK != result)
    {
        return result;
    }

    wiz_NetInfo actual = {0};
    const int8_t status = ctlnetwork(CN_GET_NETINFO, &actual);
    if (BSP_W5500_OK != sg_status)
    {
        return sg_status;
    }
    if (0 != status)
    {
        return BSP_W5500_CONFIG;
    }
    memcpy(p_info->mac, actual.mac, sizeof(p_info->mac));
    memcpy(p_info->ip, actual.ip, sizeof(p_info->ip));
    memcpy(p_info->mask, actual.sn, sizeof(p_info->mask));
    memcpy(p_info->gateway, actual.gw, sizeof(p_info->gateway));
    p_info->link_up = link;
    return BSP_W5500_OK;
}

/**
 * @brief Program static IPv4 settings and allow hardware ICMP echo replies.
 * @return BSP_W5500_CONFIG for mismatched registers, or the first SPI error.
 * @note The cable may be disconnected during configuration.
 */
w5500_status_t W5500_ConfigureNetwork(void)
{
    wiz_NetInfo config =
    {
        .mac  =     NETWORK_MAC,
        .ip   =      NETWORK_IP,
        .sn   =    NETWORK_MASK,
        .gw   = NETWORK_GATEWAY,
        .dhcp =  NETINFO_STATIC,
    };
    w5500_status_t result = W5500_BeginIO();
    if (BSP_W5500_OK != result)
    {
        return result;
    }

    /************ 1. Enable ping and write IPv4 *************/
    const uint8_t mode = getMR();
    setMR((uint8_t)(mode & ~(MR_RST | MR_PB)));
    const int8_t status = ctlnetwork(CN_SET_NETINFO, &config);
    const uint8_t check = getMR();
    if (BSP_W5500_OK != sg_status)
    {
        return sg_status;
    }
    if ((0 != status) || (0U != (check & MR_PB)))
    {
        return BSP_W5500_CONFIG;
    }

    /************* 2. Verify actual registers ***************/
    w5500_network_t actual = {0};
    result = W5500_ReadNetwork(&actual);
    if (BSP_W5500_OK != result)
    {
        return result;
    }
    if ((0 != memcmp(config.mac, actual.mac, sizeof(config.mac))) ||
        (0 != memcmp(config.ip, actual.ip, sizeof(config.ip))) ||
        (0 != memcmp(config.sn, actual.mask, sizeof(config.sn))) ||
        (0 != memcmp(config.gw, actual.gateway, sizeof(config.gw))))
    {
        return BSP_W5500_CONFIG;
    }
    return BSP_W5500_OK;
}

/**************************** Function Definitions ****************************/
