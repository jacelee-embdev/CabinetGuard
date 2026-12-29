**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

机柜卫士（CabinetGuard）是基于 STM32H757XIH6 的单机柜环境监控终端。项目目标是在断网时持续监测温湿度和水浸状态，在触摸屏上区分环境告警与探头故障，并记录告警发生和解除的时间，供维护人员通过以太网导出。

> **当前进展 · 双核本地 A/B 升级已通过实板验证。** Cortex-M7（CM7）和 Cortex-M4（CM4）各有独立的 A、B 两个应用分区。升级时可以只切换其中一个核的固件，整板复位后另一个核仍从原分区启动。下一阶段将接入 W5500 以太网，实现网络 OTA。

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
│   └── 02_Application/                 双核 FreeRTOS 应用
└── 04_Tools/                           上位机及辅助工具（预留）
```

[版本开发计划](01_Project_Management/06_开发计划与测试规划/01_总览/CabinetGuard_版本开发计划.md) · [启动与升级设计图](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/) · [硬件参考资料](02_Reference/)

## 双核如何启动

1. **CM7 先启动。** 裸机 Bootloader 读取外部 EEPROM 中的启动记录，选择 CM7 的 A 区或 B 区，校验向量表后跳转。
2. **CM7 应用启动 CM4。** CM7 应用独立选择 CM4 分区，将目标地址写入共享 RAM，再释放 CM4。CM4 BootStub 校验请求并跳转到指定应用。
3. **两核分别确认。** CM4 通过共享 RAM 报告启动成功，CM7 核对分区后更新 EEPROM。CM7 自身稳定运行满 50 秒后确认。运行期间，CM7 持续检查两核心跳并负责喂狗。

## 本地升级与调试

| 工程入口 | 构建产物 | 使用说明 |
| --- | --- | --- |
| [Bootloader](03_Firmware/01_Bootloader/README_zh.md) | 2 份引导固件 | 先核对双核启动选项，再烧录 CM7 Bootloader 和 CM4 BootStub |
| [Application](03_Firmware/02_Application/README_zh.md) | 4 份应用固件 | 分别构建两核的 A/B 镜像，按各自的链接地址烧录 |

通过 J-Link 连接 RTT 通道 0，发送 `status` 查看双核分区。预先烧录目标固件后，用 `upgrade` 申请 CM7 升级，或用 `upgrade_cm4` 申请 CM4 升级。命令中的长度和 CRC32 必须来自对应的 BIN 文件。

## 实板验证

| 测试场景 | CM7、CM4 实测结果 |
| --- | --- |
| A → B、B → A | 两核均可独立切换并保存已确认分区 |
| CRC32 错误、初始栈指针或复位入口非法 | 拒绝升级，继续运行原固件 |
| 试启动期间卡死 | 连续两次未确认，下次启动自动回滚 |
| 启动确认后卡死 | IWDG1 复位整板，保留已确认分区 |
| 非活动区只有半包时断电 | 重新上电后仍从原分区启动，拒绝不完整固件 |
| 试启动确认前断电一次 | 重新上电后按剩余次数重试，启动成功后确认新分区 |

半包由 J-Link 模拟，恢复时重新烧录完整固件。当前未实现断点续传，尚未验证网络传输中断及单次 Flash 或 EEPROM 写入过程中掉电。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
