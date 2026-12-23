**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 双核日志（SEGGER RTT 与 USART1）

[机柜卫士](../../README_zh.md)的双核应用固件。CM7 和 CM4 使用 EasyLogger 输出日志，`printf()` 共用同一输出通道。通过 J-Link/SWD 即可读取两核的 RTT 日志。

[工程配置](STM32H757XIH6.ioc)使用 STM32CubeMX 6.16.1 和 STM32CubeH7 V1.12.1。双核架构见 [ST AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf)。

## 日志调用关系

```text
       printf()                     log_i() / log_d()
          ↓                                 ↓
       _write()                     elog_port_output()
          └────────────────┬────────────────┘
                           ↓
                      Debug_Write()
                           ↓
                   Debug_Lock()  [HSEM1]
          ┌────────────────┴────────────────┐
          ↓                                 ↓
   Debug_RttWrite()                  Debug_UartWrite()
          ↓                                 ↓
SEGGER_RTT_Write(0, …)                   USART1
          └────────────────┬────────────────┘
                           ↓
                     Debug_Unlock()
```

HSEM1 保护一次 `Debug_Write()` 调用。[EasyLogger](Middlewares_User/EasyLogger/port/elog_port.c) 每次提交一条完整日志，单次 `printf()` 可能分多次写入。

## 本次关键变更与实现步骤

在 `005-dual-core-easylogger-integration` 的基础上，新增 SEGGER RTT 并设为默认输出，保留 USART1。

1. **引入 RTT 源码**。[CM7](Makefile/CM7/Makefile) 和 [CM4](Makefile/CM4/Makefile) 的 Makefile 添加 RTT 头文件路径，仅编译 RTT 组件中的 `SEGGER_RTT.c`，沿用原有日志格式化方式。
2. **配置控制块和缓冲区**。在 [SEGGER_RTT_Conf.h](Middlewares_User/SEGGER_RTT/SEGGER_RTT_Conf.h) 中设置通道 0，上行 4096 字节，下行 16 字节。采用非阻塞模式，上行空间不足时跳过整次写入。
3. **映射共享内存**。[CM7](Makefile/CM7/stm32h757xx_flash_CM7.ld) 和 [CM4](Makefile/CM4/stm32h757xx_flash_CM4.ld) 的链接脚本从 SRAM4 的 `0x38000000` 起预留 8 KiB，将 `.rtt_cb` 和 `.rtt_buffer` 按 32 字节对齐放入 `.rtt_shared (NOLOAD)`，避开启动清零范围。两核共用读写索引。
4. **配置 CM7 MPU**。在 `MPU_Config()` 后调用 [MPU_ConfigRttRegion()](CM7/BSP/MPU/bsp_mpu.c)，用区域 1 将共享区设为可共享、不可缓存、不可执行。D-Cache 保持关闭。
5. **初始化共享 RTT**。仅 CM7 在 [Debug_Init()](Common/Debug/debug.c) 中调用 `SEGGER_RTT_Init()`，完成后释放 HSEM1。CM4 取得 HSEM1 后才能写入。
6. **扩展日志输出接口**。`Debug_Write()` 根据 `DEBUG_OUTPUT_MODE` 选择新增的 `Debug_RttWrite()` 或原有的 `Debug_UartWrite()`。上层调用不变。

## 构建和烧录

在 [debug.h](Common/Debug/debug.h) 中将 `DEBUG_OUTPUT_MODE` 设为 `DEBUG_OUTPUT_RTT`（默认）或 `DEBUG_OUTPUT_UART`。将 `DEBUG_LOG_ENABLE` 设为 `0U` 可关闭日志。两核配置须一致，修改后重新构建并烧录两核。

将 GNU Make 和 Arm GNU Toolchain 加入 `PATH`，在本目录运行[总 Makefile](Makefile/Makefile)。

```sh
make -C Makefile
```

| 核心 | 输出路径（省略 .elf、.hex、.bin） | Flash 起始地址 |
|---|---|---|
| [CM7](CM7/Core/Src/main.c) | `Makefile/CM7/build/STM32H757XIH6_CM7` | `0x08000000` |
| [CM4](CM4/Core/Src/main.c) | `Makefile/CM4/build/STM32H757XIH6_CM4` | `0x08100000` |

用 VS Code 打开 `03_Firmware/02_Application`，核对[构建任务](.vscode/tasks.json)和[调试配置](.vscode/launch.json)中的工具路径。按 F5 运行 `Build All`，依次构建 CM4、CM7。构建成功后，Cortex-Debug 通过 J-Link/SWD 加载两个 ELF，停在 CM7 的 `main()`。再按 F5 运行。

## 查看日志

- **RTT**。调试时在 RTT Viewer 选择 `Existing Session`，指定控制块地址 `0x38000000`，查看通道 0。独立连接时先结束调试，选择 `STM32H757XI_M7`、SWD、4000 kHz。彩色输出见 [RTT 移植说明](Docs/06_SEGGER_RTT移植.md)。
- **[USART1](CM7/Core/Src/usart.c)**。PA9（TX）接 3.3 V USB 转串口模块的 RX 并共地，终端设为 115200、8N1、无流控。

在中断开启、HAL 时基正常的主循环中打印。获取 HSEM1 最多等 100 ms，等待单个串口标志最多 5 ms，超时可能截断输出。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
