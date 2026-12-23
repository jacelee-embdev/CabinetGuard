[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Dual-Core Logging with SEGGER RTT and USART1

> **The [CabinetGuard](../../README.md) dual-core firmware foundation is complete as of v0.7.1.** Starting with an STM32CubeMX project, we redirected `printf` to USART1, serialized access from both cores and integrated EasyLogger, SEGGER RTT, SystemView and FreeRTOS. New features can now use the existing task scheduling, logging and tracing facilities.

## Key Changes and Implementation Steps

### v0.6.0 → v0.7.0 Dual-core FreeRTOS port

Version 0.7.0 ports the bare-metal firmware from v0.6.0 (`007-dual-core-systemview-integration`) to FreeRTOS while retaining HSEM0 startup synchronization and the shared RTT control block.

1. **Let CubeMX manage TIM2 initialization.** We originally wrote [tim.c](CM7/Core/Src/tim.c) and [tim.h](CM7/Core/Inc/tim.h) by hand. Because the [.ioc file](STM32H757XIH6.ioc) already configures TIM2, CubeMX overwrites both files when it regenerates the project. We kept the generated files after confirming that the initialization interface and counter settings matched the original implementation. CM7 still starts TIM2, and SystemView on both cores continues to use the same 10 MHz time base.
2. **Protect logging across tasks.** In [elog_port.c](Middlewares_User/EasyLogger/port/elog_port.c), create one mutex per core with `xSemaphoreCreateMutex()`. Once the scheduler starts, EasyLogger acquires the mutex before formatting a record and releases it after output. The port deletes the mutex on shutdown. HSEM1 still coordinates writes between cores.
3. **Assign the time bases.** Move the HAL tick to a dedicated timer on each core and reserve SysTick for FreeRTOS.

   | Purpose | CM7 | CM4 |
   |---|---|---|
   | HAL | TIM6, 1 kHz | TIM7, 1 kHz |
   | FreeRTOS | SysTick, 1 kHz | SysTick, 1 kHz |
   | SystemView | TIM2, 10 MHz | Shared TIM2 |

4. **Generate both FreeRTOS projects.** In STM32CubeMX 6.16.1 with STM32CubeH7 V1.12.1, select `CMSIS_V2` for both cores. Each core builds FreeRTOS V10.3.1 separately, runs its own scheduler and manages a 15 KiB heap with `heap_4.c`.
5. **Adapt the existing bare-metal SystemView tracing to FreeRTOS.** Configure the trace macros and include `SEGGER_SYSVIEW_FreeRTOS.h` in the [CM7](CM7/Core/Inc/FreeRTOSConfig.h) and [CM4](CM4/Core/Inc/FreeRTOSConfig.h) copies of `FreeRTOSConfig.h`. Register `SYSVIEW_X_OS_TraceAPI` in [system_view.c](Common/SystemView/system_view.c) and reuse the existing RTT channels and TIM2 timestamps.
6. **Update the build.** The [CM7](Makefile/CM7/Makefile) and [CM4](Makefile/CM4/Makefile) Makefiles now include the kernel, the CMSIS-RTOS v2 wrapper, the HAL time base and `SEGGER_SYSVIEW_FreeRTOS.c`. The existing middleware and shared memory layout remain in place.
7. **Move periodic logging into tasks.** Define `LOG_TAG` in each core’s `freertos.c`. Give each `defaultTask` a 1 KiB stack and call `vTaskDelay()` after each log message.

   | Task source | Tag | Log macro | Delay |
   |---|---|---|---|
   | [CM7](CM7/Core/Src/freertos.c) | `CM7` | `log_i()` | 1000 ms |
   | [CM4](CM4/Core/Src/freertos.c) | `CM4` | `log_d()` | 2000 ms |

8. **Verify on hardware.** Both images built successfully. After flashing via J-Link, both tasks printed `System Running...` on RTT channel 0 at the intervals shown above.

### v0.7.0 → v0.7.1 SystemView kernel patch

The patch updates the FreeRTOS V10.3.1 sources shared by both cores in v0.7.0 (`008-dual-core-freertos-integration`). Search for `SystemView patch` to find the changes.

9. **Add the kernel interfaces.** [FreeRTOS.h](Middlewares/Third_Party/FreeRTOS/Source/include/FreeRTOS.h) provides default trace hooks. [task.h](Middlewares/Third_Party/FreeRTOS/Source/include/task.h#L1444) declares `pxTaskGetStackStart()`, and [tasks.c](Middlewares/Third_Party/FreeRTOS/Source/tasks.c#L3895) implements it to return the base address of a task’s stack.
10. **Correct ready-state events.** Record when a task leaves the ready state for the delayed, overflow delayed or suspended list. When a priority change moves a ready task between lists, [prvReaddTaskToReadyList()](Middlewares/Third_Party/FreeRTOS/Source/tasks.c#L224) avoids reporting a second ready event.
11. **Trace interrupts.** [port.c](Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM4F/port.c#L496) records SysTick entry and exit. Both the SysTick handler and `portEND_SWITCHING_ISR()` in [portmacro.h](Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM4F/portmacro.h#L93) report whether the interrupt requested a context switch on exit.
12. **Verify both cores.** Both images built with SystemView enabled and disabled. The following captures show the hardware test with tracing enabled.

**SystemView** recorded four `defaultTask` activations on Core 0 and two on Core 1 in about 4.86 seconds.

[![SystemView dual-core timeline](Images/systemview-dual-core.png)](Images/systemview-dual-core.png)

**J-Link RTT Viewer** shows an `I/CM7` message every second and a `D/CM4` message every two seconds.

[![Dual-core SEGGER RTT logs](Images/rtt-dual-core.png)](Images/rtt-dual-core.png)

**API convention** — CubeMX-generated code uses CMSIS-RTOS v2. Handwritten code uses the native FreeRTOS API.

## Dual-core debug output

[![Debug_Lock acquires HSEM1 before writing to RTT or USART1 and Debug_Unlock releases it afterward](Images/debug-output.svg)](Images/debug-output.svg)

### Why use both a mutex and HSEM1?

EasyLogger adds timestamps, severity levels and tags to distinguish messages from the two cores. [DEBUG_OUTPUT_MODE](Common/Debug/debug.h) selects RTT channel 0 (default) or [USART1](CM7/Core/Src/usart.c). [SystemView](Middlewares_User/SystemView/Inc/SEGGER_SYSVIEW_Conf.h) uses channels 1 and 2.

- **Tasks on the same core.** Once the scheduler starts, [elog_output()](Middlewares_User/EasyLogger/src/elog.c#L592) [takes the local mutex](Middlewares_User/EasyLogger/port/elog_port.c#L122) before formatting and [releases it](Middlewares_User/EasyLogger/port/elog_port.c#L149) after the write returns. Other logging tasks block instead of overwriting the same `log_buf`. The HSEM fast-take operation uses process ID 0 for every task on a core, so it cannot distinguish them.
- **Writes from different cores.** Each core has its own mutex. Both [elog_port_output()](Middlewares_User/EasyLogger/port/elog_port.c#L103) and `_write()` call [Debug_Write()](Common/Debug/debug.c#L234), which acquires HSEM1 before accessing the shared output and [releases HSEM1](Common/Debug/debug.c#L192) whether the write succeeds or fails. `printf` bypasses the EasyLogger mutex. HSEM1 protects one write at a time.

### Why keep interrupts enabled and stay out of critical sections?

Both approaches delay local interrupt handling while leaving the other core free to write. Disabling interrupts sets `PRIMASK`. A FreeRTOS critical section uses `BASEPRI` to mask interrupt priorities 5–15 in this project. Both block the priority-15 HAL tick interrupt from TIM6 or TIM7. With `HAL_GetTick()` frozen, the 100 ms software timeout cannot expire if HSEM1 remains busy.

[Debug_Lock()](Common/Debug/debug.c#L167) returns `-1` without polling HSEM1 if any of `IPSR`, `PRIMASK`, `BASEPRI` or `FAULTMASK` is nonzero. During normal polling it also returns `-1` if the lock is still unavailable after 100 ms. EasyLogger drops the record in either case without retrying. An interrupt handler cannot wait for a mutex. Notify a task to log the event instead.

## SRAM4 debug memory layout

The [CM7](Makefile/CM7/stm32h757xx_flash_CM7.ld#L44-L47) and [CM4](Makefile/CM4/stm32h757xx_flash_CM4.ld#L43-L46) linker scripts divide the first 32 KiB of SRAM4 into four regions. The [MPU](CM7/BSP/MPU/bsp_mpu.c) disables caching for this area.

[![SRAM4 debug regions](Images/sram4-debug-layout.svg)](Images/sram4-debug-layout.svg)

When connecting with J-Link, enter **`0x38000000` as the shared RTT control block address** for all three channels. Up buffers carry logs and events to the host. Down buffers carry commands to the board. Alignment padding places each buffer on a 32-byte boundary.

## Build and flash

Run [`make -C Makefile`](Makefile/Makefile) here. Each core has its own `build/` directory. Open this directory in VS Code and press F5 to [build](.vscode/tasks.json) CM4 followed by CM7 and [flash both images](.vscode/launch.json). When CM7 stops at `main()`, press F5 again to run.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
