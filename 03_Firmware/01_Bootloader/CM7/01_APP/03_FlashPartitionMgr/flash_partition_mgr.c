/*******************************************************************************
 * Copyright (C) 2026 JesMicro.
 * SPDX-License-Identifier: MIT
 *
 * @file flash_partition_mgr.c
 *
 * @par dependencies
 * - flash_partition_mgr.h
 * - stddef.h
 * - stm32h7xx.h
 * - flash_layout.h
 *
 * @author Jace | Development Dept. | JesMicro
 *
 * @brief Resolve application slots and validate STM32H757 boot vectors.
 *
 * Processing flow:
 *
 * Reject unknown cores and slots before indexing the layout. Use the local
 * startup symbol to identify the linked image. Check each reset entry
 * against the complete vector table and the exclusive end of its slot.
 *
 * @version v0.8.3 2026-12-25
 *
 * @note 1 tab == 4 spaces! No Flash writes or EEPROM access.
 *
 ******************************************************************************/

/********************************** Includes **********************************/

#include "flash_partition_mgr.h"  /* Module header                            */

#include <stddef.h>               /* C standard library                       */

#include "stm32h7xx.h"            /* MCU SDK / HAL                            */

#include "flash_layout.h"         /* System configuration                    */

/********************************** Includes **********************************/

/********************************** Defines ***********************************/

#if defined(CORE_CM7) == defined(CORE_CM4)
#error "Select exactly one CabinetGuard core"
#elif defined(CORE_CM7)
#define PARTITION_LOCAL_CORE FLASH_CORE_CM7       /* Local CM7 build.         */
#else
#define PARTITION_LOCAL_CORE FLASH_CORE_CM4       /* Local CM4 build.         */
#endif  /* CORE_CM7 and CORE_CM4 */

#define PARTITION_THUMB_BIT    (1U)                          /* Thumb marker. */
#define PARTITION_VECTOR_COUNT (16U + WAKEUP_PIN_IRQn + 1U)  /* Vector count. */

_Static_assert(FLASH_PARTITION_SECTOR_BYTES == FLASH_SECTOR_SIZE,
               "Sector geometry differs from STM32H757");
_Static_assert(FLASH_CM7_BOOT_BASE == FLASH_BANK1_BASE &&
               FLASH_CM4_STUB_BASE == FLASH_BANK2_BASE,
               "Fixed boot entries must start their banks");
_Static_assert(FLASH_CM7_APP_A_BASE ==
               FLASH_CM7_BOOT_BASE + FLASH_SECTOR_SIZE &&
               FLASH_CM7_APP_A_BASE + FLASH_PARTITION_SLOT_BYTES ==
               FLASH_CM7_RESERVE_BASE &&
               FLASH_CM7_APP_B_BASE ==
               FLASH_CM7_RESERVE_BASE + FLASH_SECTOR_SIZE &&
               FLASH_CM7_APP_B_BASE + FLASH_PARTITION_SLOT_BYTES ==
               FLASH_CM4_STUB_BASE, "Invalid Bank 1 partition layout");
_Static_assert(FLASH_CM4_APP_A_BASE ==
               FLASH_CM4_STUB_BASE + FLASH_SECTOR_SIZE &&
               FLASH_CM4_APP_A_BASE + FLASH_PARTITION_SLOT_BYTES ==
               FLASH_CM4_RESERVE_BASE &&
               FLASH_CM4_APP_B_BASE ==
               FLASH_CM4_RESERVE_BASE + FLASH_SECTOR_SIZE &&
               FLASH_CM4_APP_B_BASE + FLASH_PARTITION_SLOT_BYTES ==
               FLASH_END + 1U, "Invalid Bank 2 partition layout");

/********************************** Defines ***********************************/

/**************************** Variable Definitions ****************************/

/* Defined by the local startup assembly, including Bootloader and Stub. */
extern const uint32_t g_pfnVectors[];

static const flash_partition_t sg_cm7_slots[] =
{
    [FLASH_SLOT_A] = {FLASH_CM7_APP_A_BASE, FLASH_PARTITION_SLOT_BYTES,
                      FLASH_CM7_INITIAL_MSP, 1U, 1U, 3U},
    [FLASH_SLOT_B] = {FLASH_CM7_APP_B_BASE, FLASH_PARTITION_SLOT_BYTES,
                      FLASH_CM7_INITIAL_MSP, 1U, 5U, 7U},
};

static const flash_partition_t sg_cm4_slots[] =
{
    [FLASH_SLOT_A] = {FLASH_CM4_APP_A_BASE, FLASH_PARTITION_SLOT_BYTES,
                      FLASH_CM4_INITIAL_MSP, 2U, 1U, 3U},
    [FLASH_SLOT_B] = {FLASH_CM4_APP_B_BASE, FLASH_PARTITION_SLOT_BYTES,
                      FLASH_CM4_INITIAL_MSP, 2U, 5U, 7U},
};

/**************************** Variable Definitions ****************************/

/**************************** Function Definitions ****************************/

/**
 * @brief Look up the immutable descriptor for an application slot.
 *
 * @param[in] core : Target core, FLASH_CORE_CM7 or FLASH_CORE_CM4.
 * @param[in] slot : Application slot A or B on that core.
 *
 * @return const flash_partition_t * : Static slot descriptor.
 * @retval NULL The core or slot is unknown.
 *
 * @note The descriptor describes the layout only. The caller must check that
 *       the target is safe to erase.
 */
const flash_partition_t *FlashPartition_GetInfo(
                                    const flash_core_t                     core,
                                    const flash_slot_t                     slot
                                                                               )
{
    /********** 1. Reject invalid array indices ***********/
    if ((FLASH_SLOT_A != slot) && (FLASH_SLOT_B != slot))
    {
        return NULL;
    }

    /****** 2. Select the table for the target core *******/
    switch (core)
    {
        case FLASH_CORE_CM7:
            return &sg_cm7_slots[slot];

        case FLASH_CORE_CM4:
            return &sg_cm4_slots[slot];

        default:
            return NULL;
    }
}

/**
 * @brief Map a byte address to an application slot on the selected core.
 *
 * @param[in] core    : Target core, FLASH_CORE_CM7 or FLASH_CORE_CM4.
 * @param[in] address : Absolute byte address to classify.
 *
 * @return flash_slot_t : Slot containing the address.
 * @retval FLASH_SLOT_A       The address lies in A.
 * @retval FLASH_SLOT_B       The address lies in B.
 * @retval FLASH_SLOT_INVALID Unknown core or address outside both slots.
 *
 * @note Each interval includes its base and excludes its upper bound. Boot,
 *       stub and reserved sectors never match.
 */
flash_slot_t FlashPartition_SlotFromAddress(
                                    const flash_core_t                     core,
                                    const uint32_t                      address
                                                                               )
{
    /********** 1. Look up both slot descriptors **********/
    const flash_partition_t * const p_a =
        FlashPartition_GetInfo(core, FLASH_SLOT_A);
    const flash_partition_t * const p_b =
        FlashPartition_GetInfo(core, FLASH_SLOT_B);

    /********** 2. Check offsets within A and B ***********/
    /* Check the lower bound before subtracting the slot base. */
    if ((NULL != p_a) && (address >= p_a->base) &&
        ((address - p_a->base) < p_a->size_bytes))
    {
        return FLASH_SLOT_A;
    }
    if ((NULL != p_b) && (address >= p_b->base) &&
        ((address - p_b->base) < p_b->size_bytes))
    {
        return FLASH_SLOT_B;
    }

    /******* 3. Reject addresses outside both slots *******/
    return FLASH_SLOT_INVALID;
}

/**
 * @brief Identify the local image from the linked vector table address.
 *
 * @return flash_slot_t : Local application slot.
 * @retval FLASH_SLOT_A       The local vector table starts at A.
 * @retval FLASH_SLOT_B       The local vector table starts at B.
 * @retval FLASH_SLOT_INVALID Boot, stub or an unexpected link address.
 *
 * @note This uses the startup symbol, independent of VTOR relocation. The peer
 *       core must report its own running slot.
 */
flash_slot_t FlashPartition_RunningSlot(void)
{
    /********* 1. Locate the linked vector table **********/
    const uint32_t address = (uint32_t)(uintptr_t)g_pfnVectors;
    const flash_slot_t slot = FlashPartition_SlotFromAddress(
        PARTITION_LOCAL_CORE, address);
    const flash_partition_t * const p_info =
        FlashPartition_GetInfo(PARTITION_LOCAL_CORE, slot);

    /*********** 2. Require an exact slot base ************/
    if ((NULL == p_info) || (address != p_info->base))
    {
        return FLASH_SLOT_INVALID;
    }
    return slot;
}

/**
 * @brief Find the opposite slot for a known running application.
 *
 * @param[in] running : Confirmed running slot of the target core.
 *
 * @return flash_slot_t : Candidate for an update.
 * @retval FLASH_SLOT_A       B is running.
 * @retval FLASH_SLOT_B       A is running.
 * @retval FLASH_SLOT_INVALID No running slot could be established.
 *
 * @note Boot policy must still protect any confirmed rollback image.
 */
flash_slot_t FlashPartition_InactiveSlot(const flash_slot_t running)
{
    /********** 1. Exchange the two known slots ***********/
    if (FLASH_SLOT_A == running)
    {
        return FLASH_SLOT_B;
    }
    if (FLASH_SLOT_B == running)
    {
        return FLASH_SLOT_A;
    }

    /********* 2. Reject an unknown running slot **********/
    return FLASH_SLOT_INVALID;
}

/**
 * @brief Check the initial stack and reset entry against a known layout.
 *
 * @param[in] p_info : Valid descriptor obtained from FlashPartition_GetInfo.
 * @param[in] msp    : Initial stack pointer from vector word zero.
 * @param[in] reset  : Raw reset vector including the Thumb bit.
 *
 * @return flash_partition_status_t : Structural validation result.
 * @retval FLASH_PARTITION_OK          Both vector words match the layout.
 * @retval FLASH_PARTITION_ERROR_MSP   The initial stack top is incorrect.
 * @retval FLASH_PARTITION_ERROR_RESET The Thumb bit or entry range is invalid.
 *
 * @note The first code byte follows the full interrupt vector table. The slot
 *       end is exclusive.
 */
static flash_partition_status_t FlashPartition_Validate(
                                    const flash_partition_t * const      p_info,
                                    const uint32_t                          msp,
                                    const uint32_t                        reset
                                                                               )
{
    /************ 1. Match the exact stack top ************/
    if (msp != p_info->initial_msp)
    {
        return FLASH_PARTITION_ERROR_MSP;
    }

    /******** 2. Compute the allowed code interval ********/
    /* Strip the Thumb bit only for the address comparison. */
    const uint32_t entry = reset & ~PARTITION_THUMB_BIT;
    const uint32_t first = p_info->base +
                           PARTITION_VECTOR_COUNT * sizeof(uint32_t);
    const uint32_t limit = p_info->base + p_info->size_bytes;

    /***** 3. Require a Thumb entry in that interval ******/
    if ((0U == (reset & PARTITION_THUMB_BIT)) ||
        (entry < first) || (entry >= limit))
    {
        return FLASH_PARTITION_ERROR_RESET;
    }
    return FLASH_PARTITION_OK;
}

/**
 * @brief Check two supplied vector words without reading target Flash.
 *
 * @param[in] core  : Target core, FLASH_CORE_CM7 or FLASH_CORE_CM4.
 * @param[in] slot  : Application slot A or B on that core.
 * @param[in] msp   : Initial stack pointer from vector word zero.
 * @param[in] reset : Raw reset vector including the Thumb bit.
 *
 * @return flash_partition_status_t : Structural validation result.
 * @retval FLASH_PARTITION_OK          Both vector words match the layout.
 * @retval FLASH_PARTITION_ERROR_SLOT  The core or slot is unknown.
 * @retval FLASH_PARTITION_ERROR_MSP   The initial stack top is incorrect.
 * @retval FLASH_PARTITION_ERROR_RESET The Thumb bit or entry range is invalid.
 *
 * @note This checks structure only. The writer checks the actual image length
 *       and CRC separately.
 */
flash_partition_status_t FlashPartition_CheckVectors(
                                    const flash_core_t                     core,
                                    const flash_slot_t                     slot,
                                    const uint32_t                          msp,
                                    const uint32_t                        reset
                                                                               )
{
    /******* 1. Resolve the requested core and slot *******/
    const flash_partition_t * const p_info = FlashPartition_GetInfo(core, slot);
    if (NULL == p_info)
    {
        return FLASH_PARTITION_ERROR_SLOT;
    }

    /********* 2. Validate the supplied snapshot **********/
    return FlashPartition_Validate(p_info, msp, reset);
}

/**
 * @brief Read and validate the two boot words in a mapped application slot.
 *
 * @param[in] core : Target core, FLASH_CORE_CM7 or FLASH_CORE_CM4.
 * @param[in] slot : Application slot A or B on that core.
 *
 * @return flash_partition_status_t : Structural validation result.
 * @retval FLASH_PARTITION_OK          Both vector words match the layout.
 * @retval FLASH_PARTITION_ERROR_SLOT  The core or slot is unknown.
 * @retval FLASH_PARTITION_ERROR_MSP   The initial stack top is incorrect.
 * @retval FLASH_PARTITION_ERROR_RESET The Thumb bit or entry range is invalid.
 *
 * @note Keep the target bank idle throughout both reads. This function does
 *       not check the image CRC or select a boot target.
 */
flash_partition_status_t FlashPartition_CheckSlot(
                                    const flash_core_t                     core,
                                    const flash_slot_t                     slot
                                                                               )
{
    /******** 1. Validate the slot before reading *********/
    const flash_partition_t * const p_info = FlashPartition_GetInfo(core, slot);
    if (NULL == p_info)
    {
        return FLASH_PARTITION_ERROR_SLOT;
    }

    /********* 2. Read the stack and reset words **********/
    const volatile uint32_t * const p_vectors =
        (const volatile uint32_t *)(uintptr_t)p_info->base;
    const uint32_t msp   = p_vectors[0U];
    const uint32_t reset = p_vectors[1U];

    /************ 3. Check the vector snapshot ************/
    return FlashPartition_Validate(p_info, msp, reset);
}

/**************************** Function Definitions ****************************/
