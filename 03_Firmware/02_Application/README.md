[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Dual-Core Logging with SEGGER RTT and USART1

[CabinetGuard](../../README.md) v0.7.0 runs a separate FreeRTOS instance on each core. Connect a J-Link probe to RTT channel 0 and use the log tags to distinguish CM7 from CM4.

## Key Changes and Implementation Steps

This release ports the bare-metal firmware from v0.6.0 (`007-dual-core-systemview-integration`) to FreeRTOS while retaining HSEM0 startup synchronization and the shared RTT control block.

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

**API convention** — CubeMX-generated code uses CMSIS-RTOS v2. Handwritten code uses the native FreeRTOS API.

## Dual-core debug output

Both output paths call [Debug_Write()](Common/Debug/debug.c#L234). Standard output reaches it through `_write()`, and EasyLogger uses [elog_port_output()](Middlewares_User/EasyLogger/port/elog_port.c#L103). A record is dropped if the 100 ms wait for HSEM1 expires.

```text
  printf() / puts()                log_i() / log_d()
         |                                 |
      _write()                  elog_output()  [local mutex]
         |                                 |
         |                         elog_port_output()
         +-----------------+---------------+
                           |
                     Debug_Write()  [HSEM1]
                           |
                  +--------+--------+
                  |                 |
              RTT CH0             USART1
```

Set `DEBUG_OUTPUT_MODE` in [debug.h](Common/Debug/debug.h) to switch from the default RTT output to [USART1](CM7/Core/Src/usart.c). The [SystemView channels](Middlewares_User/SystemView/Inc/SEGGER_SYSVIEW_Conf.h) operate independently of the log output.

## SRAM4 debug memory layout

The [CM7](Makefile/CM7/stm32h757xx_flash_CM7.ld#L44-L47) and [CM4](Makefile/CM4/stm32h757xx_flash_CM4.ld#L43-L46) linker scripts divide the first 32 KiB of SRAM4 into four regions. The [MPU](CM7/BSP/MPU/bsp_mpu.c) disables caching for this area.

```text
           ┌─ RTT_RAM  ·  CM7 + CM4 ─────────────── 8 KiB ─┐
0x38000000 │  RTT control block  (_SEGGER_RTT)      168 B  │
0x380000A8 │  Alignment padding                      24 B  │
0x380000C0 │  CH0 Down                               16 B  │
0x380000D0 │  Alignment padding                      16 B  │
0x380000E0 │  CH0 Up  ·  printf / EasyLogger       4096 B  │
0x380010E0 │  Unused                               3872 B  │
           ├─ SYSVIEW_CM7  ·  SystemView ────────── 8 KiB ─┤
0x38002000 │  CH1 Down  ·  CM7 commands               8 B  │
0x38002008 │  Alignment padding                      24 B  │
0x38002020 │  CH1 Up  ·  CM7 events                8160 B  │
           ├─ SYSVIEW_CM4  ·  SystemView ────────── 8 KiB ─┤
0x38004000 │  CH2 Down  ·  CM4 commands               8 B  │
0x38004008 │  Alignment padding                      24 B  │
0x38004020 │  CH2 Up  ·  CM4 events                8160 B  │
           ├─ TRACE_SPARE ───────────────────────── 8 KiB ─┤
0x38006000 │  Reserved                             8192 B  │
0x38008000 └───────────────────────────────────────────────┘
```

- **Use the control block address** `0x38000000` when connecting. J-Link reads the buffer addresses, capacities and read/write offsets for all three channels from the shared `_SEGGER_RTT` control block.
- **Up** carries logs and trace events from the board to the host. **Down** carries data from the host to the board, including SystemView commands to start and stop recording.
- **Alignment padding** places the next buffer on a 32-byte boundary. **Unused** marks the space left in the RTT region. **TRACE_SPARE** reserves a full 8 KiB for future use.

## Build and flash

Run [`make -C Makefile`](Makefile/Makefile) here. Each core has its own `build/` directory. Open this directory in VS Code and press F5 to [build](.vscode/tasks.json) CM4 followed by CM7 and [flash both images](.vscode/launch.json). When CM7 stops at `main()`, press F5 again to run.

## Record with SystemView

Enable `SYSTEM_VIEW_ENABLE` in [system_view.h](Common/SystemView/system_view.h). In [SystemView](https://www.segger.com/downloads/systemview/), press **Alt + Enter** and select J-Link, USB, `STM32H757XI_M7`, SWD and 4000 kHz. Set the core count to 2 and the RTT control block address to `0x38000000`. Click **Finish**. Press **F5** to start, **Shift + F5** to stop and **Ctrl + S** to save.

**Trace coverage** — v0.7.0 connects the task tracing interface and leaves the kernel unchanged. The plan for v0.7.1 is to add task state and interrupt trace hooks, then verify the full timeline.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
