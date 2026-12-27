**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

机柜卫士是一款面向单个机柜的环境监控终端，主控为 STM32H757XIH6 双核微控制器。项目目标是在离线状态下持续监测柜内温湿度和水浸状态，在触摸屏上区分环境异常与探头故障，并记录告警发生和解除的时间，供维护人员通过以太网导出日志。

> **当前进展**　已完成内部 Flash 驱动、双核 A/B 分区管理、CRC 校验及外部 EEPROM 驱动开发。CM7 本地固件写入、Application EEPROM 读写及多任务互斥访问均已通过上板验证。下一阶段将实现固件启动记录管理、双副本机制、试启动及异常回滚。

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
│       ├── 01_总览/
│       └── 02_Bootloader与OTA开发/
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
│   ├── 01_Bootloader/                  # CM7 裸机引导程序
│   └── 02_Application/                 # CM7 App A（FreeRTOS）
└── 04_Tools/                           # 上位机及辅助工具
```

[开发计划总览](01_Project_Management/06_开发计划与测试规划/01_总览/)包含版本计划和软硬件接口资源分配表。[硬件参考资料](02_Reference/)按主控、开发板及外围模块分类整理。

## 当前固件

两个工程使用独立的 Flash 分区，可同时烧录到同一块开发板上。本阶段由 Cortex-M7（CM7）运行，暂不唤醒 Cortex-M4（CM4）。

| 工程 | Flash 起始地址 | 分区大小 | 当前职责 |
| --- | --- | --- | --- |
| [Bootloader](03_Firmware/01_Bootloader/README_zh.md) | `0x08000000` | 128 KiB | 裸机运行，校验并引导 App A，具备内部 Flash 和外部 EEPROM 访问能力 |
| [Application](03_Firmware/02_Application/README_zh.md) | `0x08020000` | 384 KiB | App A 接管中断并启动 FreeRTOS，支持非活动槽固件分包写入及 EEPROM 多任务互斥访问 |

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
