**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

> **当前进展**　[Bootloader 与 OTA 总体设计](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/)已完成。[8 张设计图](#bootloader-与-ota-设计图)涵盖系统架构、Flash 分区、RAM 布局、EEPROM 分区、双核启动与交互、OTA 升级流程及回滚机制。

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
│   ├── 01_Bootloader/                  # Boot 工程（双核裸机）
│   └── 02_Application/                 # App 工程（双核 FreeRTOS）
└── 04_Tools/                           # 上位机及辅助工具
```

## 当前进度

按设计，CM7 和 CM4 各有 A/B 两个应用分区，每次只升级一个核。CM7 通过以太网接收固件，写入目标核的非活动分区，并将试启动状态保存到 EEPROM。若新固件在规定次数内未能确认启动，目标核将回滚到已确认版本。

[03_Firmware](03_Firmware/) 下的两套工程目前可分别构建和调试。[Bootloader](03_Firmware/01_Bootloader/README_zh.md) 的两核各自运行裸机主循环，[Application](03_Firmware/02_Application/README_zh.md) 的两核各自运行 FreeRTOS。固件引导、升级和回滚功能尚未实现。

传感器采集、触摸屏显示和告警逻辑尚未实现，上位机工具目录仅含占位文件。

[开发计划总览](01_Project_Management/06_开发计划与测试规划/01_总览/)收录了版本开发计划和软硬件接口资源分配表。[硬件参考资料](02_Reference/)按类别整理了 STM32H757、开发板及外围器件和模块的技术资料，涵盖存储、以太网、液晶触摸屏、温湿度与水浸传感器、RS485 通信等。

## Bootloader 与 OTA 设计图

点击图片查看原图，也可打开 [draw.io 源文件目录](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/)。

**01 · 总体架构**

[![双核与外设连接](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/01_系统架构设计_Bootloader与OTA总体架构图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/01_系统架构设计_Bootloader与OTA总体架构图.drawio.png)

<details>
<summary>02 · Flash 分区</summary>

[![双核 A/B 分区](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/02_存储空间设计_Flash分区图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/02_存储空间设计_Flash分区图.drawio.png)

</details>

<details>
<summary>03 · RAM 布局</summary>

[![共享内存布局](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/03_存储空间设计_RAM布局图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/03_存储空间设计_RAM布局图.drawio.png)

</details>

<details>
<summary>04 · EEPROM 分区</summary>

[![启动记录双副本](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/04_存储空间设计_EEPROM分区图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/04_存储空间设计_EEPROM分区图.drawio.png)

</details>

<details>
<summary>05 · 双核启动流程</summary>

[![双核启动确认](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/05_运行流程设计_双核启动流程图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/05_运行流程设计_双核启动流程图.drawio.png)

</details>

<details>
<summary>06 · OTA 升级流程</summary>

[![传输与试启动](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/06_运行流程设计_OTA升级流程图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/06_运行流程设计_OTA升级流程图.drawio.png)

</details>

<details>
<summary>07 · 双核交互时序</summary>

[![双核同步时序](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/07_运行流程设计_双核交互时序图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/07_运行流程设计_双核交互时序图.drawio.png)

</details>

<details>
<summary>08 · 固件升级状态机与回滚机制</summary>

[![试启动与回滚](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/08_可靠性设计_固件升级状态机与回滚机制图.drawio.png)](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/08_可靠性设计_固件升级状态机与回滚机制图.drawio.png)

</details>

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
