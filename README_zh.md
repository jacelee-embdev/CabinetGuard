**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

机柜卫士（CabinetGuard）是基于 STM32H757XIH6 的单机柜环境监控项目。CM7 和 CM4 分别运行 FreeRTOS，拥有独立的 A/B 应用分区。CM7 通过 W5500 接收网络升级包，并管理两核的启动和运行监测。

[Bootloader · 分区与启动](03_Firmware/01_Bootloader/README_zh.md) · [Application · 构建与网络升级](03_Firmware/02_Application/README_zh.md)

## 双核启动与固件升级

上电后，CM7 Bootloader 根据 EEPROM 记录选择 CM7 应用。CM7 应用将 CM4 的目标分区写入共享内存，再释放 CM4。CM4 BootStub 校验并跳转后，CM4 应用报告运行分区并持续发送心跳。

**CM7 网络 OTA** 由开发板主动连接 Qt 上位机，将收到的固件写入 CM7 的非运行分区。设备校验固件后自动复位，先试运行新镜像，稳定运行后再确认。若两次试启动都未确认，设备会回退到原分区。

## 实板验证

| 项目 | 验证结果 |
| --- | --- |
| 双核引导 | 两核可独立选择 A/B 分区，CM7 能收到 CM4 的启动应答和心跳 |
| 网络升级 | CM7 已完成 A → B 和 B → A 双向升级，确认后断电重启仍运行新分区 |
| 异常恢复 | 设备拒绝超容量、目标分区不匹配和 CRC32 错误的镜像。传输中断或部分写入后断电，原分区仍可启动 |

## 工程目录

| 目录 | 内容 |
| --- | --- |
| [01_Project_Management](01_Project_Management/) | 需求、设计、硬件选型与测试规划 |
| [02_Reference](02_Reference/) | 主控、开发板、存储器与外设资料 |
| [03_Firmware/01_Bootloader](03_Firmware/01_Bootloader/README_zh.md) | CM7 Bootloader 与 CM4 BootStub，两份引导固件 |
| [03_Firmware/02_Application](03_Firmware/02_Application/README_zh.md) | CM7、CM4 各有 A/B 两份应用固件 |
| [04_Tools](04_Tools/) | [CM7 OTA 实板验收脚本与记录](04_Tools/OTA/README.md) |

[版本开发计划](01_Project_Management/06_开发计划与测试规划/01_总览/CabinetGuard_版本开发计划.md) · [启动与升级设计图](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/)

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
