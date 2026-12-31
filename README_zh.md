**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

机柜卫士（CabinetGuard）是基于 STM32H757XIH6 的单机柜环境监控终端。项目目标是在断网时持续监测温湿度和水浸状态，在触摸屏上区分环境告警与探头故障，并记录告警发生和解除的时间，供维护人员通过以太网导出。

> **双核网络 OTA 已通过实板功能验收。** Cortex-M7（CM7）通过 W5500 连接电脑上的 TCP 服务端。每次可选择 CM7 或 Cortex-M4（CM4），将固件写入该核的备用分区。两核随整机复位，另一核保持原分区。新固件连续两次试启动未获确认时，系统回到该核上次确认的分区。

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
│   └── 02_Application/                 双核 FreeRTOS 应用与 W5500 网络 OTA
└── 04_Tools/                           项目工具（预留）
```

[版本开发计划](01_Project_Management/06_开发计划与测试规划/01_总览/CabinetGuard_版本开发计划.md) · [启动与升级设计图](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/) · [硬件参考资料](02_Reference/)

## 双核启动与固件构建

[CM7 Bootloader](03_Firmware/01_Bootloader/README_zh.md) 根据 EEPROM 记录选择并启动 CM7 应用。随后，[CM7 应用](03_Firmware/02_Application/README_zh.md) 为 CM4 选择分区，由 BootStub 启动 CM4 应用。两核各有独立的 A/B 分区，共生成 2 份引导固件和 4 份应用固件。

## 实板验证

- 使用 Qt 上位机分别完成 CM4 的 B → A → B 和 CM7 的 A → B → A 升级，四次均收到启动确认。最终运行 CM7 A、CM4 B。
- 实板还验证了断线、错误镜像、CRC 错误、双核试启动失败回滚，以及 CM4 接收部分固件后断电再上电的恢复。详见[应用工程的测试步骤与实板记录](03_Firmware/02_Application/README_zh.md#qt-ota-实板验收)。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
