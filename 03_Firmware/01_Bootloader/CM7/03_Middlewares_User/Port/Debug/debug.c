/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file debug.c
 *
 * @par dependencies
 * - debug.h
 * - errno.h
 * - limits.h
 * - stddef.h
 * - stdint.h
 * - stdio.h
 * - unistd.h
 * - stm32h7xx_hal.h
 * - SEGGER_RTT.h (CM7 startup or RTT output)
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Serialize CM7 bootloader output through USART1 or RTT.
 *
 * Processing flow:
 *
 * Route Newlib writes and caller-provided buffers through Debug_Write.
 * Hold HSEM1 for one complete UART or RTT write, including error paths.
 *
 * @version v1.0 2026-12-22
 *
 * @note 1 tab == 4 spaces! CM7 initializes the shared output.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "debug.h"                /* Module header                            */

#include <errno.h>                /* C standard library                       */
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include "stm32h7xx_hal.h"        /* MCU SDK / HAL                            */

#include "SEGGER_RTT.h"           /* Middleware                               */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define DEBUG_LOCK_TIMEOUT_MS     (100U)  /* Wait for the other core.         */
#define DEBUG_TX_TIMEOUT_MS         (5U)  /* Wait for one UART flag.          */
#define DEBUG_STDOUT_BUFFER_BYTES (128U)  /* Line buffer per core.            */

#define DEBUG_RTT_ALIGNED_SIZE(bytes)                                         \
    (((bytes) + SEGGER_RTT_BUFFER_ALIGNMENT - 1U) &                           \
     ~(SEGGER_RTT_BUFFER_ALIGNMENT - 1U))

#if (DEBUG_OUTPUT_MODE != DEBUG_OUTPUT_UART) && \
    (DEBUG_OUTPUT_MODE != DEBUG_OUTPUT_RTT)
#error "Unsupported debug output mode."
#endif  /* DEBUG_OUTPUT_MODE */

/********************************** Defines ***********************************/

/******************************** UART Output *********************************/

#if DEBUG_LOG_ENABLE && (DEBUG_OUTPUT_MODE == DEBUG_OUTPUT_UART)
/**
 * @brief Poll a USART1 transmit flag with a wrap-safe tick timeout.
 *
 * @param[in] flag : Transmit register empty or transmission complete flag.
 *
 * @return int : Operation status.
 * @retval 0  The requested flag is set.
 * @retval -1 Invalid flag, unavailable transmitter or timeout.
 */
static int Debug_WaitForFlag(const uint32_t flag)
{
    /********* 1. Check the transmitter and flag **********/
    if (((USART_ISR_TXE_TXFNF != flag) && (USART_ISR_TC != flag)) ||
        !__HAL_RCC_USART1_IS_CLK_ENABLED() ||
        (0U == (USART1->ISR & USART_ISR_TEACK)))
    {
        return -1;
    }

    /******** 2. Bound the wait with the HAL tick *********/
    const uint32_t start = HAL_GetTick();
    while (0U == (USART1->ISR & flag))
    {
        if ((HAL_GetTick() - start) >= DEBUG_TX_TIMEOUT_MS)
        {
            return -1;
        }
    }

    return 0;
}

/**
 * @brief Send a byte buffer while the caller holds HSEM1.
 *
 * @param[in] p_data : Readable buffer with at least size bytes.
 * @param[in] size   : Byte count from 1 to INT_MAX.
 *
 * @return Byte count after transmission completes, or -1 on failure.
 */
static int Debug_UartWrite(const uint8_t * const p_data, const size_t size)
{
    /************* 1. Validate the byte range *************/
    if ((NULL == p_data) || (0U == size) || (size > INT_MAX))
    {
        return -1;
    }

    /******* 2. Send bytes as USART1 becomes ready ********/
    for (size_t i = 0U; i < size; i++)
    {
        if (0 != Debug_WaitForFlag(USART_ISR_TXE_TXFNF))
        {
            return -1;
        }
        USART1->TDR = p_data[i];
    }

    /*********** 3. Wait for the last stop bit ************/
    if (0 != Debug_WaitForFlag(USART_ISR_TC))
    {
        return -1;
    }

    return (int)size;
}
#endif  /* UART output */

/******************************** UART Output *********************************/

/********************************* RTT Output *********************************/

/**
 * @brief Check the shared RTT control block without changing either ring.
 *
 * @return int : Operation status.
 * @retval 0  Channel 0 is ready for reuse.
 * @retval -1 The identifier, configuration or ring state is invalid.
 */
static int Debug_IsRttInitialized(void)
{
    const volatile SEGGER_RTT_CB * const p_rtt = &_SEGGER_RTT;
    const volatile SEGGER_RTT_BUFFER_UP * const p_up = &p_rtt->aUp[0];
    const volatile SEGGER_RTT_BUFFER_DOWN * const p_down = &p_rtt->aDown[0];

    /************ 1. Check the RTT identifier *************/
    /* Store the ID backwards to avoid a false J-Link match in Flash. */
    static const char s_reverse_id[] = "\0\0\0\0\0\0TTR REGGES";
    const size_t id_size = sizeof(s_reverse_id) - 1U;
    for (size_t i = 0U; i < id_size; i++)
    {
        if (s_reverse_id[id_size - 1U - i] != p_rtt->acID[i])
        {
            return -1;
        }
    }

    /************ 2. Check the channel counts *************/
    if ((SEGGER_RTT_MAX_NUM_UP_BUFFERS != p_rtt->MaxNumUpBuffers) ||
        (SEGGER_RTT_MAX_NUM_DOWN_BUFFERS != p_rtt->MaxNumDownBuffers))
    {
        return -1;
    }

    /********** 3. Check the channel 0 addresses **********/
    /* Both aligned rings follow the control block in either link order. */
    const uintptr_t first = (uintptr_t)p_rtt +
                            DEBUG_RTT_ALIGNED_SIZE(sizeof(*p_rtt));
    const uintptr_t up = (uintptr_t)p_up->pBuffer;
    const uintptr_t down = (uintptr_t)p_down->pBuffer;
    const int down_first = (first == down) &&
        ((first + DEBUG_RTT_ALIGNED_SIZE(BUFFER_SIZE_DOWN)) == up);
    const int up_first = (first == up) &&
        ((first + DEBUG_RTT_ALIGNED_SIZE(BUFFER_SIZE_UP)) == down);
    if (!down_first && !up_first)
    {
        return -1;
    }

    /************ 4. Check the ring capacities ************/
    if ((BUFFER_SIZE_UP != p_up->SizeOfBuffer) ||
        (BUFFER_SIZE_DOWN != p_down->SizeOfBuffer))
    {
        return -1;
    }

    /******** 5. Check the read and write offsets *********/
    if ((p_up->RdOff >= BUFFER_SIZE_UP) || (p_up->WrOff >= BUFFER_SIZE_UP) ||
        (p_down->RdOff >= BUFFER_SIZE_DOWN) ||
        (p_down->WrOff >= BUFFER_SIZE_DOWN))
    {
        return -1;
    }

    return 0;
}

/**
 * @brief Prepare shared RTT before starting SystemView or debug output.
 *
 * @return int : Operation status.
 * @retval 0  The retained or newly initialized control block is valid.
 * @retval -1 The control block is still invalid after initialization.
 */
int Debug_RttInit(void)
{
    /********* 1. Preserve a valid pair of rings **********/
    if (0 == Debug_IsRttInitialized())
    {
        return 0;
    }

    /*********** 2. Initialize and verify once ************/
    SEGGER_RTT_Init();
    return Debug_IsRttInitialized();
}

#if DEBUG_LOG_ENABLE && (DEBUG_OUTPUT_MODE == DEBUG_OUTPUT_RTT)
/**
 * @brief Write to RTT channel 0 while the caller holds HSEM1.
 *
 * @param[in] p_data : Readable buffer with at least size bytes.
 * @param[in] size   : Byte count from 1 to INT_MAX.
 *
 * @return Byte count on success, or -1 for invalid input or a skipped write.
 *
 * @note Channel 0 skips the entire write if the ring buffer lacks space.
 */
static int Debug_RttWrite(const uint8_t * const p_data, const size_t size)
{
    /************* 1. Validate the byte range *************/
    if ((NULL == p_data) || (0U == size) || (size > INT_MAX))
    {
        return -1;
    }

    /********** 2. Verify the complete RTT write **********/
    const unsigned int written = SEGGER_RTT_Write(0U, p_data, (unsigned)size);
    if (written != size)
    {
        return -1;
    }

    return (int)written;
}
#endif  /* RTT output */

/********************************* RTT Output *********************************/

/************************** Common Logging Functions **************************/

#if DEBUG_LOG_ENABLE
/**
 * @brief Acquire the inter-core output lock with a running HAL tick.
 *
 * @param[in] timeout_ms : Positive wait limit in milliseconds.
 *
 * @return int : Operation status.
 * @retval 0  This core owns HSEM1.
 * @retval -1 Invalid timeout, unsafe calling context or lock timeout.
 */
static int Debug_Lock(const uint32_t timeout_ms)
{
    /******* 1. Require an unmasked thread context ********/
    if ((0U == timeout_ms) || (0U != __get_IPSR()) ||
        (0U != __get_PRIMASK()) || (0U != __get_BASEPRI()) ||
        (0U != __get_FAULTMASK()) || !__HAL_RCC_HSEM_IS_CLK_ENABLED())
    {
        return -1;
    }

    /******** 2. Bound the wait with the HAL tick *********/
    const uint32_t start = HAL_GetTick();
    while (HAL_OK != HAL_HSEM_FastTake(DEBUG_HSEM_ID))
    {
        if ((HAL_GetTick() - start) >= timeout_ms)
        {
            return -1;
        }
    }
    __DMB();

    return 0;
}

/**
 * @brief Release HSEM1 after all output accesses by this core.
 *
 * @return None.
 */
static void Debug_Unlock(void)
{
    /********* 1. Publish writes before unlocking *********/
    __DMB();
    HAL_HSEM_Release(DEBUG_HSEM_ID, 0U);
}
#endif  /* DEBUG_LOG_ENABLE */

/**
 * @brief Prepare the selected output and set up local stdout buffering.
 *
 * @return int : Operation status.
 * @retval 0  Ready or logging disabled.
 * @retval -1 Missing semaphore clock or failed stream setup.
 */
int Debug_Init(void)
{
#if DEBUG_LOG_ENABLE
    /*********** 1. Check the output lock clock ***********/
    static char s_buffer[DEBUG_STDOUT_BUFFER_BYTES];

    if (!__HAL_RCC_HSEM_IS_CLK_ENABLED())
    {
        return -1;
    }

    /************** 2. Enable line buffering **************/
    const int result = setvbuf(stdout, s_buffer, _IOLBF, sizeof(s_buffer));
    if (0 != result)
    {
        return -1;
    }
#endif  /* DEBUG_LOG_ENABLE */

    return 0;
}

/**
 * @brief Serialize one buffer from Newlib or a logging adapter.
 *
 * @param[in] p_data : Readable buffer, optional for a zero-length write.
 * @param[in] size   : Requested byte count, at most INT_MAX.
 *
 * @return Byte count, zero for empty or disabled output, or -1 on failure.
 */
int Debug_Write(const void * const p_data, const size_t size)
{
    /*************** 1. Validate the buffer ***************/
    if (0U == size)
    {
        return 0;
    }
    if ((NULL == p_data) || (size > INT_MAX))
    {
        return -1;
    }

#if DEBUG_LOG_ENABLE
    /************* 2. Acquire the output lock *************/
    if (0 != Debug_Lock(DEBUG_LOCK_TIMEOUT_MS))
    {
        return -1;
    }

    /********* 3. Write and release on all paths **********/
#if DEBUG_OUTPUT_MODE == DEBUG_OUTPUT_UART
    const int result = Debug_UartWrite(p_data, size);
#elif DEBUG_OUTPUT_MODE == DEBUG_OUTPUT_RTT
    const int result = Debug_RttWrite(p_data, size);
#endif  /* DEBUG_OUTPUT_MODE */
    Debug_Unlock();

    return result;
#else
    return 0;
#endif  /* DEBUG_LOG_ENABLE */
}

/**
 * @brief Override the weak CubeMX syscall for Newlib stdout and stderr.
 *
 * @param[in] file   : Standard output or standard error descriptor.
 * @param[in] p_data : Newlib buffer, optional when len is zero.
 * @param[in] len    : Nonnegative number of bytes requested.
 *
 * @return Bytes consumed, or -1 with errno set on failure.
 *
 * @note Disabled logging consumes the request without using the output.
 */
int _write(const int file, char * const p_data, const int len)
{
    /******* 1. Validate the descriptor and buffer ********/
    if ((STDOUT_FILENO != file) && (STDERR_FILENO != file))
    {
        errno = EBADF;
        return -1;
    }
    if ((len < 0) || ((len > 0) && (NULL == p_data)))
    {
        errno = EINVAL;
        return -1;
    }

    /*********** 2. Map output errors to errno ************/
    const int result = Debug_Write(p_data, (size_t)len);
    if (result < 0)
    {
        errno = EIO;
        return -1;
    }

    /************ 3. Report the consumed bytes ************/
#if DEBUG_LOG_ENABLE
    return result;
#else
    return len;
#endif  /* DEBUG_LOG_ENABLE */
}

/************************** Common Logging Functions **************************/
