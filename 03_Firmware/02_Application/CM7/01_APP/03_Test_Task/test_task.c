/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file test_task.c
 *
 * @par dependencies
 * - test_task.h, stddef.h, string.h, FreeRTOS.h, task.h
 * - SEGGER_RTT.h, debug.h, elog.h, network_task.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Forward local W5500 diagnostics from RTT to the network task.
 *
 * @version v0.8.7 2026-12-29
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

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#define TEST_RTT_CHANNEL   (0U)  /* J-Link terminal input.                    */
#define TEST_POLL_MS      (10U)  /* Delay between input polls.                */
#define TEST_LINE_BYTES   (64U)  /* Includes the terminating zero.            */
#define TEST_COMMANDS     "w5500 | net | tcp [open|close]"

/********************************** Defines ***********************************/

/**************************** Function Definitions ****************************/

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
 * @brief Read W5500 commands from RTT terminal zero.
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
