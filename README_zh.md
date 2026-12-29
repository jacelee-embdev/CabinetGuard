**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

机柜卫士（CabinetGuard）是基于 STM32H757XIH6 的单机柜环境监控终端。项目目标是在断网时持续监测温湿度和水浸状态，在触摸屏上区分环境告警与探头故障，并记录告警发生和解除的时间，供维护人员通过以太网导出。

> **当前进展 · W5500 以太网通信已通过实板验证。** Cortex-M7（CM7）通过 SPI1 驱动 W5500，主动连接电脑上的 TCP 服务器。开发板能原样回显数据，在网线重新接入或服务器重启后自动重连。当前网络功能用于通信测试，尚未接入 OTA 固件传输与写入。

## 工程目录

```text
CabinetGuard/
├── 01_Project_Management/              需求、方案与测试规划
│   ├── 01_需求分析/
│   ├── 02_功能定义与功能图谱/
│   ├── 03_技术方案分析与制定/
│   ├── 04_硬件选型/
│   ├── 05_设计风险分析/
│   └── 06_开发计划与测试规划/
│       ├── 01_总览/
│       └── 02_Bootloader与OTA开发/
├── 02_Reference/                       硬件资料
│   ├── 01_MCU/
│   ├── 02_Development_Board/
│   ├── 03_SDRAM/
│   ├── 04_SD_NAND/
│   ├── 05_W5500/
│   ├── 06_LCD_Touch/
│   ├── 07_Temperature_Humidity/
│   ├── 08_Water_Leak/
│   ├── 09_EEPROM/
│   └── 10_RS485/
├── 03_Firmware/                        嵌入式固件
│   ├── 01_Bootloader/                  CM7 Bootloader 与 CM4 BootStub
│   └── 02_Application/                 双核 FreeRTOS 应用与 W5500 网络通信
└── 04_Tools/                           上位机及辅助工具（预留）
```

[版本开发计划](01_Project_Management/06_开发计划与测试规划/01_总览/CabinetGuard_版本开发计划.md) · [启动与升级设计图](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/) · [硬件参考资料](02_Reference/)

## 双核启动与固件构建

[CM7 Bootloader](03_Firmware/01_Bootloader/README_zh.md) 根据 EEPROM 记录选择并启动 CM7 应用。随后，[CM7 应用](03_Firmware/02_Application/README_zh.md) 为 CM4 选择分区，由 BootStub 启动 CM4 应用。两核各有独立的 A/B 分区，共生成 2 份引导固件和 4 份应用固件。

## 实板验证

- **以太网通信**　W5500 通过 Ping、TCP 回显及断线重连测试。
- **双核 A/B 引导**　已验证两核独立切换分区、拒绝无效固件、试启动失败回滚和断电后重试。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
