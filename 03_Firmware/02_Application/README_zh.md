**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 CubeMX 基础工程

## 工程概述

这是[机柜卫士](../../README_zh.md)的双核应用基础工程。两核初始化后均进入空循环，当前固件不会主动输出串口日志。

[STM32H757XIH6.ioc](STM32H757XIH6.ioc) 使用 STM32CubeMX 6.16.1 和 STM32CubeH7 V1.12.1。双核架构见 [ST 应用笔记 AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf)。

## 本次关键变更与实现步骤

本次在 `001-project-structure` 预留的应用固件目录中新增双核 CubeMX 基础工程。

1. **选择芯片**。新建工程，选择 `STM32H757XIH6`（TFBGA240），保留 Cortex-M7 和 Cortex-M4。两核的 HAL 时基均选 SysTick。

2. **配置调试接口**。在 `DEBUG` 中选择 `Serial Wire`，保留 PA13（SWDIO）和 PA14（SWCLK）用于 SWD 调试。

3. **配置外部时钟**。在 `RCC` 中将 HSE 设为旁路模式（Bypass），由 PH0（OSC_IN）输入 25 MHz 外部时钟。将 PC14、PC15 分配给 LSE 晶振。当前启动代码只初始化 HSE。

4. **配置时钟树**。在 `Clock Configuration` 中选 HSE 直接驱动 SYSCLK，不启用 PLL。SYSCLK、AHB 和 APB1～APB4 均不分频，两核和总线均为 25 MHz。

5. **配置 USART1**。将 [USART1](CM7/Core/Src/usart.c) 分配给 CM7，选择异步模式（Asynchronous）。PA9 为 TX，PA10 为 RX。串口设为 115200、8N1（8 位数据、无校验、1 位停止位），关闭硬件流控。

6. **生成工程**。在 `Project Manager` 中将工程命名为 `STM32H757XIH6`，工具链选 `Makefile`。在 `Code Generator` 中选择按外设生成 `.c` 和 `.h` 文件，并在重新生成时保留用户代码。保存 `.ioc`，点击 `Generate Code`。

## 启动流程

1. [CM4](CM4/Core/Src/main.c) 启用硬件信号量 HSEM 0 的通知，进入 Stop 模式等待唤醒。
2. [CM7](CM7/Core/Src/main.c) 等待 CM4 进入 Stop 模式，调用 `SystemClock_Config()` 配置时钟，再获取并释放 HSEM 0 唤醒 CM4。
3. CM4 清除通知标志并调用 `HAL_Init()`。CM7 确认 CM4 已唤醒后，依次调用 `MX_GPIO_Init()` 和 `MX_USART1_UART_Init()`。

## 构建与验证

将 GNU Make 和 Arm GNU 工具链（`arm-none-eabi-`）加入 `PATH`，在本目录执行以下命令。

```bash
make -C Makefile
```

[总 Makefile](Makefile/Makefile) 依次为 CM4、CM7 生成 `.elf`、`.hex` 和 `.bin`。

| 内核 | 输出目录 | 固件文件名前缀 | Flash 链接起始地址 |
| --- | --- | --- | --- |
| Cortex-M4 | `Makefile/CM4/build/` | `STM32H757XIH6_CM4` | `0x08100000` |
| Cortex-M7 | `Makefile/CM7/build/` | `STM32H757XIH6_CM7` | `0x08000000` |

GNU Make 4.4.1 和 Arm GCC 15.2.1 全量构建通过，向量表地址与上表一致。GDB 离线检查有编码警告，两核的 `main` 断点均定位到当前源码。

## VS Code 烧录与调试

> **烧录前请核对 CM4 目标。** [CM4 Makefile](Makefile/CM4/Makefile) 定义了 `CORE_CM4`，但编译参数为 `-mcpu=cortex-m7`，[启动汇编](Makefile/CM4/startup_stm32h757xx_CM4.s) 也声明了 `.cpu cortex-m7`。

用 VS Code 打开 `03_Firmware/02_Application`，安装 Cortex-Debug，核对 [launch.json](.vscode/launch.json) 中的 J-Link 路径。按 F5 执行 [Build All](.vscode/tasks.json)。构建失败时[停止调试](.vscode/settings.json)，成功后通过 J-Link/SWD 依次加载 CM4、CM7 的 ELF，停在 CM7 的 `main`。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
