/*********************************************************************
*                   (c) SEGGER Microcontroller GmbH                  *
*                        The Embedded Experts                        *
*                           www.segger.com                           *
**********************************************************************
*                                                                    *
*         SEGGER SystemView  * Real-time application analysis        *
*              https://github.com/SEGGERMicro/SystemView             *
*                                                                    *
**********************************************************************

---------------------------END-OF-HEADER------------------------------

Purpose : SEGGER SystemView configuration file.
          Override the defaults in SEGGER_SYSVIEW_ConfDefaults.h here.

Additional information:
  Required defines which must be set are:
    SEGGER_SYSVIEW_GET_TIMESTAMP
    SEGGER_SYSVIEW_GET_INTERRUPT_ID
  For known compilers and cores, these might be set to good defaults
  in SEGGER_SYSVIEW_ConfDefaults.h.

  SystemView needs a (nestable) locking mechanism.
  If not defined, the RTT locking mechanism is used,
  which then needs to be properly configured.
*/

#ifndef SEGGER_SYSVIEW_CONF_H
#define SEGGER_SYSVIEW_CONF_H

/********************************** Includes **********************************/

#include "stm32h7xx.h"            /* MCU SDK / HAL                            */

#include "SEGGER_RTT_Conf.h"      /* Middleware                               */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#if defined(CORE_CM7)
#define SEGGER_SYSVIEW_RTT_CHANNEL (1U)          /* CM7 event stream.         */
#define SEGGER_SYSVIEW_ID_BASE     (0x20000000U) /* CM7 DTCM.                 */
#define SEGGER_SYSVIEW_CORE_NAME   "CM7"
#elif defined(CORE_CM4)
#define SEGGER_SYSVIEW_RTT_CHANNEL (2U)          /* CM4 event stream.         */
#define SEGGER_SYSVIEW_ID_BASE     (0x10000000U) /* CM4 SRAM alias.           */
#define SEGGER_SYSVIEW_CORE_NAME   "CM4"
#else
#error "Select the CabinetGuard CPU core."
#endif  /* CORE_CM7 */

#if SEGGER_SYSVIEW_RTT_CHANNEL >= SEGGER_RTT_MAX_NUM_DOWN_BUFFERS
#error "SystemView needs a matching RTT down channel."
#endif  /* SEGGER_SYSVIEW_RTT_CHANNEL */

/* Both cores sample the same free-running counter, including at trace start. */
#define SEGGER_SYSVIEW_GET_TIMESTAMP()     (TIM2->CNT)
#define SEGGER_SYSVIEW_GET_INTERRUPT_ID()  (__get_IPSR())
#define SEGGER_SYSVIEW_TIMESTAMP_FREQ      (10000000U)

/* Leave one aligned line for the 8-byte command buffer in each 8 KiB slot. */
#define SEGGER_SYSVIEW_SECTION             ".sysview_buffer"
#define SEGGER_SYSVIEW_CPU_CACHE_LINE_SIZE (32U)
#define SEGGER_SYSVIEW_RTT_BUFFER_SIZE     (8192U - 32U)

/********************************** Defines ***********************************/

#endif  // SEGGER_SYSVIEW_CONF_H

/*************************** End of file ****************************/
