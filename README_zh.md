**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

> **v0.8.0** 补充了[器件和模块手册](02_Reference/)，并为后续 OTA 开发准备了两套基础工程，分别是双核裸机 [Bootloader](03_Firmware/01_Bootloader/README_zh.md) 和双核 FreeRTOS [Application](03_Firmware/02_Application/README_zh.md)。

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
│   ├── 01_Bootloader/                  # Boot 工程（双核裸机）
│   └── 02_Application/                 # App 工程（双核 FreeRTOS）
└── 04_Tools/                           # 上位机及辅助工具
```

## 当前进度

[02_Reference](02_Reference/) 按硬件类别整理了 STM32H757、开发板及外围器件和模块的技术资料，涵盖存储、以太网、液晶触摸屏、温湿度与水浸传感器、RS485 通信等。

[03_Firmware](03_Firmware/) 下的两套工程目前可分别构建和调试。Bootloader 的两核各自运行裸机主循环，Application 的两核各自运行 FreeRTOS。固件引导、升级和回滚功能尚未实现。

[项目管理](01_Project_Management/)下已整理 6 份文档，涵盖需求、功能、技术方案、硬件选型、风险及测试计划。传感器采集、触摸屏显示和告警逻辑尚未实现，上位机工具目录仅含占位文件。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
