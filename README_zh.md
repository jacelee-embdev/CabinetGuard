**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

# 机柜卫士

机柜卫士是一款面向单个机柜的环境监控终端，主控为 STM32H757XIH6 双核微控制器。项目目标是在离线状态下持续监测柜内温湿度和水浸状态，在触摸屏上区分环境异常与探头故障，并记录告警发生和解除的时间，供维护人员通过以太网导出日志。

> **当前进展 · V0.8.5**　CM7 已通过 App A 与 App B 双向切换、CRC32 错误拦截和启动确认的上板测试。IWDG 异常复位与自动回滚已实现，待上板验证。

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
│   └── 02_Application/                 # CM7 App A/B（FreeRTOS）
└── 04_Tools/                           # 上位机及辅助工具
```

[开发计划总览](01_Project_Management/06_开发计划与测试规划/01_总览/)包含版本计划和软硬件接口资源分配表。[硬件参考资料](02_Reference/)按主控、开发板及外围模块分类整理。

## 当前固件

本阶段仅运行 CM7。[Bootloader](03_Firmware/01_Bootloader/README_zh.md) 从 EEPROM 读取启动记录并选择分区。[Application](03_Firmware/02_Application/README_zh.md) 校验固件、申请试启动并确认新分区。

| 固件 | Flash 起始地址 | 分区大小 |
| --- | --- | ---: |
| Bootloader | `0x08000000` | 128 KiB |
| App A | `0x08020000` | 384 KiB |
| App B | `0x080A0000` | 384 KiB |

## CM7 本地升级实测 · App A → App B

### RTT 实测日志

![CM7 从 App A 切换到 App B 的 RTT 日志](01_Project_Management/06_开发计划与测试规划/02_Bootloader与OTA开发/CM7_AB_RTT_V0.8.5.png)

### 日志解读

**Bootloader → App A 接收命令 → 系统复位 → Bootloader → App B 试启动 → 确认 B 区**

1. **首次启动 Bootloader。** CM7 从 `0x08000000` 启动并读取 EEPROM。`Active slot : APP A`、`Pending slot : NONE`、`Boot trial : 0` 表明 A 区已确认，没有待试固件。
2. **跳转到 A 区。** `Jumping to APP A` 后，应用打印 `Running Slot : APP A` 和向量表地址 `0x08020000`。
3. **App A 接收升级命令。** RTT 测试任务收到 `upgrade B 53076 0xFB2A3A89 805`，校验预先烧录的 B 区固件。
4. **保存请求并复位。** `Pending CM7 APP B, version=805. Resetting.` 表明校验通过，App A 已将试启动请求写入 EEPROM，随后触发系统复位。
5. **重新进入 Bootloader。** 再次读取 EEPROM 后，`Active slot` 仍为 A，`Pending slot` 为 B，`Boot trial` 从 3 减至 2。
6. **跳转到 B 区试启动。** `Jumping to APP B` 后，应用打印 `Running Slot : APP B` 和向量表地址 `0x080A0000`。此时 B 已运行，尚未确认。
7. **确认 B 区。** 第 46.022 秒出现 `Watchdog: Healthy`，心跳正常。第 50.074 秒出现 `Confirmed CM7 APP B.`，B 成为已确认分区。
8. **核对结果。** `status` 返回 `running=B active=B pending=NONE trial=0`，试启动状态已清除。

> **复测提示**　先烧录 Bootloader 和 A/B 两份固件。重新构建后按目标 BIN 生成升级命令。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](LICENSE) 文件。第三方组件遵循各自的许可证。
