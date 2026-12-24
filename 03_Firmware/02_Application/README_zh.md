**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 双核日志（SEGGER RTT 与 USART1）

**Application（App 工程）** 是[机柜卫士](../../README_zh.md) v0.8.0 为后续 OTA 开发准备的双核 FreeRTOS 基线。[CM7](CM7/Core/Src/freertos.c) 和 [CM4](CM4/Core/Src/freertos.c) 各自运行独立的调度器，由默认任务周期性输出日志。

后续将基于本工程实现升级包接收，并在新固件启动成功后向 [Bootloader](../01_Bootloader/README_zh.md) 确认版本。

## 构建与调试

在本目录运行 [`make -C Makefile`](Makefile/Makefile) 构建两核固件。也可用 VS Code 打开本目录，按 F5 [构建](.vscode/tasks.json)并通过 J-Link [烧录两核](.vscode/launch.json)。

> 两个工程目前使用相同的 Flash 地址，请分别调试。烧录一个工程会覆盖另一个工程的固件。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
