**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

> **v0.7.1 已完成[双核基础工程](03_Firmware/02_Application/README_zh.md)和开发环境搭建。** 用 STM32CubeMX 生成工程后，完成 `printf` 串口重定向和双核互斥访问 USART1，依次移植 EasyLogger、SEGGER RTT、SystemView 和 FreeRTOS。后续传感器采集、界面和告警开发可直接复用任务调度、日志和追踪功能。

机柜卫士是一款面向单个机柜的环境监控终端，目标平台为 STM32H757 双核微控制器。首期目标是在不连接电脑或网络的情况下，持续监测柜内温湿度和水浸状态，并在触摸屏上区分环境异常与探头故障。

后续计划记录告警发生和解除的时间，支持通过以太网导出日志，方便排查两次巡检之间发生的异常。是否支持远程固件升级（OTA），取决于现场能否接入维护网络并安排停机。

## 工程目录

```text
CabinetGuard/
├── 01_Project_Management/              # 项目管理
│   ├── 01_需求分析/
│   ├── 02_功能定义与功能图谱/
│   ├── 03_技术方案分析与制定/
│   ├── 04_硬件选型/
│   ├── 05_设计风险分析/
│   └── 06_开发计划与测试规划/
├── 02_Reference/                       # 参考资料
│   ├── 01_MCU/                         # 主控芯片
│   ├── 02_Development_Board/           # 开发板及板载资源
│   ├── 03_SDRAM/                       # 外部运行内存
│   ├── 04_SD_NAND/                     # 日志存储
│   ├── 05_W5500/                       # 以太网模块
│   ├── 06_LCD_Touch/                   # 液晶显示与触摸
│   ├── 07_Temperature_Humidity/        # 温湿度传感器
│   ├── 08_Water_Leak/                  # 水浸传感器
│   ├── 09_EEPROM/                      # 非易失性存储
│   └── 10_RS485/                       # RS485 通信模块
├── 03_Firmware/                        # 嵌入式固件
│   ├── 01_Bootloader/                  # 引导程序
│   └── 02_Application/                 # 双核 FreeRTOS、日志与 SystemView 追踪
└── 04_Tools/                           # 上位机及辅助工具
```

## 当前进度

[STM32H757XIH6 应用固件 v0.7.1](03_Firmware/02_Application/README_zh.md) 在 CM7（480 MHz）和 CM4（240 MHz）上分别运行 FreeRTOS V10.3.1。两核同步启动，各自用互斥锁保护 EasyLogger 日志，通过硬件信号量协调核间写入。详见[双核调试输出流程图](03_Firmware/02_Application/README_zh.md#双核调试输出)。

已在开发板上验证双核周期日志。用 J-Link 连接 SEGGER RTT 通道 0，可看到 CM7 每秒输出一条信息日志，CM4 每两秒输出一条调试日志。也可在编译时切换到 USART1。

已为 FreeRTOS 内核补充任务状态和中断追踪钩子，并在开发板上验证了 [SystemView 双核录制](03_Firmware/02_Application/README_zh.md#本次关键变更与实现步骤)。

在 `03_Firmware/02_Application/` 下运行 `make -C Makefile` 可构建两核固件。用 VS Code 打开该目录，按 F5 可依次构建 CM4 和 CM7，通过 J-Link 烧录两核并调试 CM7。

[项目管理](01_Project_Management/)下已整理 6 份文档，涵盖需求、功能、技术方案、硬件选型、风险及测试计划。传感器采集、触摸屏显示和告警逻辑尚未实现，Bootloader 与上位机工具目录仅含占位文件。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
