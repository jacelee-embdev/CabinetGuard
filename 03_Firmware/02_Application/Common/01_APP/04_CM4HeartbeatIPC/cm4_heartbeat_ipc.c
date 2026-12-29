/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file cm4_heartbeat_ipc.c
 *
 * @par dependencies
 * - cm4_heartbeat_ipc.h, stm32h7xx.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Exchange a CM4 runtime heartbeat through a single SRAM4 word.
 *
 * Processing flow:
 *
 * CM7 clears the counter before releasing CM4. Only CM4 writes it after
 * release. CM7 observes changes without clearing the counter or boot reply.
 *
 * @version v0.8.7 2026-12-29
 *
 * @note 1 tab == 4 spaces! Keep the shared word aligned and non-cacheable.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "cm4_heartbeat_ipc.h"    /* Module header                            */

#include "stm32h7xx.h"            /* MCU SDK / CMSIS                          */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

/* First word of a separate cache line above the boot handoff fields. */
#define CM4_HEARTBEAT_ADDR (0x3800F040U)

_Static_assert(0U == (CM4_HEARTBEAT_ADDR % sizeof(uint32_t)),
               "Heartbeat access must be word aligned");

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

static volatile uint32_t * const sg_p_counter =
    (volatile uint32_t *)CM4_HEARTBEAT_ADDR;

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

#if defined(CORE_CM7)
/**
 * @brief Clear a retained heartbeat before releasing CM4.
 *
 * @return None.
 *
 * @note CM4 must still be held in reset.
 */
void CM4HeartbeatIPC_Init(void)
{
    *sg_p_counter = 0U;
    __DSB();
}

/**
 * @brief Sample the CM4 counter without acknowledging or modifying it.
 *
 * @return uint32_t : Current heartbeat count, including zero after wrap.
 */
uint32_t CM4HeartbeatIPC_Read(void)
{
    const uint32_t counter = *sg_p_counter;
    __DMB();
    return counter;
}
#else
/**
 * @brief Publish one completed CM4 health check.
 *
 * @return None.
 *
 * @note Only the CM4 heartbeat task may increment this counter.
 */
void CM4HeartbeatIPC_Publish(void)
{
    __DMB();
    (*sg_p_counter)++;
}
#endif  /* CORE_CM7 */

/**************************** Function Definitions ****************************/
