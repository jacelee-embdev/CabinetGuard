**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Makefile 串口日志实验

## 工程概述

这是[机柜卫士](../../README_zh.md)的双核应用固件。CM7 通过 USART1 输出运行日志。GCC 构建时，[系统调用文件](CM7/Core/Src/syscalls.c)中的 `_write()` 逐字节调用 `__io_putchar()`。[CM4](CM4/Core/Src/main.c) 参与启动同步，初始化后进入空循环，不输出日志。

[CubeMX 工程](STM32H757XIH6.ioc)记录了引脚和时钟配置，使用 STM32CubeMX 6.16.1 和 STM32CubeH7 V1.12.1。双核架构见 [ST 应用笔记 AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf)。

## 本次关键变更与实现步骤

在 `002-cubemx-base-project` 的基础上，调整双核系统时钟，并实现 CM7 的 `printf()` 串口重定向。

1. **调整系统时钟**。将时钟源由外部 HSE 改为内部 HSI，通过 PLL1 倍频，将 CM7 主频提升至 480 MHz，CM4 主频提升至 240 MHz。

2. **添加标准头文件**。在 CM7 的 [`main.c`](CM7/Core/Src/main.c) 和 [`usart.c`](CM7/Core/Src/usart.c) 中分别添加 `#include <stdio.h>`。

3. **实现串口重定向**。在 `usart.c` 中添加以下代码，通过 USART1 逐字节发送 `printf()` 输出的内容。

   ```c
   #ifdef __GNUC__
       #define PUTCHAR_PROTOTYPE int __io_putchar(int ch)
   #else
       #define PUTCHAR_PROTOTYPE int fputc(int ch, FILE *f)
   #endif

   PUTCHAR_PROTOTYPE
   {
       uint8_t data = (uint8_t)ch;

       HAL_UART_Transmit(&huart1, &data, 1, HAL_MAX_DELAY);

       return ch;
   }
   ```

4. **测试串口打印**。在 CM7 主循环中添加以下代码，每隔约 1 秒打印一次系统运行信息。

   ```c
   printf("[CM7] System Running...\r\n");
   HAL_Delay(1000);
   ```

## 构建固件

将 GNU Make 和 Arm GNU Toolchain（`arm-none-eabi-`）加入 `PATH`。在本目录运行[总 Makefile](Makefile/Makefile)，依次构建 CM4 和 CM7。

```sh
make -C Makefile
```

单核构建用 `make -C Makefile/CM4` 或 `make -C Makefile/CM7`。每核生成 `.elf`（调试）、`.hex`（含地址）和 `.bin`（需指定起始地址）。

| 核心 | 输出文件名（不含扩展名） | Flash 起始地址 |
|---|---|---|
| CM7 | `Makefile/CM7/build/STM32H757XIH6_CM7` | `0x08000000` |
| CM4 | `Makefile/CM4/build/STM32H757XIH6_CM4` | `0x08100000` |

GNU Make 4.4.1 和 Arm GCC 15.2.1 全量构建通过，向量表地址与上表一致。GDB 离线检查时有编码警告，两核的 `main` 断点均能定位到当前源码。

## 烧录与观察

> **烧录前请核对 CM4 目标。** [CM4 Makefile](Makefile/CM4/Makefile) 定义了 `CORE_CM4`，但编译参数为 `-mcpu=cortex-m7`，[启动汇编](Makefile/CM4/startup_stm32h757xx_CM4.s) 也声明了 `.cpu cortex-m7`。

1. 确认开发板启用双核启动。将 PA9（TX）接到 3.3 V USB 转串口模块的 RX 并共地，PA10 可不接。终端设为 115200、8N1、无流控。
2. 用 VS Code 打开 `03_Firmware/02_Application`，安装 Cortex-Debug，核对 [launch.json](.vscode/launch.json) 中的 J-Link 路径。[构建任务](.vscode/tasks.json)支持 Build All、Build CM4 和 Build CM7。
3. 按 F5 执行 Build All。构建失败时[停止调试](.vscode/settings.json)，成功后通过 J-Link/SWD 依次加载 CM4、CM7 的 ELF，停在 CM7 的 `main`。
4. 再按 F5 继续运行，终端应每秒显示约一行 `[CM7] System Running...`。若无输出，检查接线、两核镜像和启动同步。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
