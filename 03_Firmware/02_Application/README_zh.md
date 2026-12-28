**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · CM7 双分区固件与启动确认

[机柜卫士](../../README_zh.md)的应用程序基于 FreeRTOS 运行，负责目标固件校验、升级申请、运行健康监测及新固件启动确认。

## 本次关键变更与实现步骤

相较 V0.8.4（`009-bootloader-ota`），V0.8.5 支持用一套源码独立构建 A/B 两份固件，并建立 Application 与 [Bootloader](../01_Bootloader/README_zh.md) 之间的升级状态管理机制。

### 1. 工程架构与核心文件

#### 1.1 双核公共模块

```text
Common/
├── 01_APP/                         公共业务层
│   ├── 01_EEPROMPartitionMgr/
│   │   └── eeprom_partition_mgr.c/.h
│   │                               启动记录读写、升级申请及启动确认
│   └── 02_FlashPartitionMgr/
│       └── flash_partition_mgr.c/.h
│                                   运行分区识别及目标分区查询
│
├── 02_System/                      公共系统配置层
│   └── Config/
│       ├── eeprom_layout.h         EEPROM 存储区域划分
│       └── flash_layout.h          Flash 分区地址及容量配置
│
├── 03_Middlewares_User/            公共中间件层
│   ├── 00_Port/                    调试、日志及系统追踪适配
│   └── CRC/
│       └── crc.c/.h                CRC16、CRC32 数据校验
│
└── 04_BSP/                         公共板级支持层（预留）
```

#### 1.2 CM7 独立模块

```text
CM7/
├── 01_APP/                         应用业务层
│   ├── 01_OS_Init/
│   │   └── os_init.c/.h            业务任务创建及初始化
│   ├── 02_Watchdog_Task/
│   │   └── watchdog_task.c/.h      健康监测、周期喂狗及启动确认
│   ├── 03_Test_Task/
│   │   └── test_task.c/.h          RTT 命令解析及本地升级测试
│   └── 04_Firmware_Writer/
│       └── firmware_writer.c/.h    非活动分区固件写入，供后续 OTA 使用
│
├── 02_System/                      系统配置层（预留）
├── 03_Middlewares_User/            中间件层（预留）
│
├── 04_BSP/                         板级支持层
│   ├── EEPROM/
│   │   └── bsp_eeprom.c/.h         EEPROM 读写及多任务互斥访问
│   ├── Flash/
│   │   └── bsp_flash.c/.h          内部 Flash 擦除、读写
│   ├── MPU/
│   │   └── bsp_mpu.c/.h            内存访问属性配置
│   └── Watchdog/
│       └── bsp_watchdog.c/.h       任务心跳、复位原因及看门狗操作
│
└── Core/                           STM32CubeMX 生成代码
```

### 2. 具体实现步骤

#### 2.1 实现单套源码双分区构建

通过 Makefile 的 `APP_SLOT` 参数选择链接脚本，`SystemInit()` 根据目标分区重定位中断向量表。

| 链接脚本 | 起始地址 |
| --- | --- |
| `stm32h757xx_flash_CM7_slot_APP_A.ld` | `0x08020000` |
| `stm32h757xx_flash_CM7_slot_APP_B.ld` | `0x080A0000` |

#### 2.2 实现本地固件升级

校验预先烧录的目标固件向量表及 CRC32，校验通过后将升级信息写入 EEPROM，并执行系统复位。

#### 2.3 实现看门狗及运行健康监测

独立看门狗任务监督默认任务心跳，启动宽限期结束后，心跳异常时停止喂狗。

| 参数 | 配置 |
| --- | ---: |
| IWDG1 喂狗周期 | 2 秒 |
| 默认任务心跳周期 | 5 秒 |
| 心跳超时阈值 | 8 秒 |
| 启动宽限时间 | 45 秒 |
| 固件确认时间 | 50 秒 |

#### 2.4 实现新固件启动确认

新固件稳定运行满 50 秒后，核对运行分区与待启动分区，更新 EEPROM 启动记录并清除试启动状态。

#### 2.5 实现 RTT 本地升级测试接口

| 命令 | 功能 |
| --- | --- |
| `status` | 查询运行分区及升级状态 |
| `upgrade` | 校验目标固件并申请升级 |
| `fail` | 模拟试启动期间程序失去响应 |

## 构建与上板验证

在 Application 工程根目录分别构建两份固件。

```bash
make -C Makefile/CM7 APP_SLOT=A
make -C Makefile/CM7 APP_SLOT=B
```

根据目标 BIN 文件自动生成 RTT 升级命令。以下示例以 B 区为目标。

```bash
make -C Makefile/CM7 APP_SLOT=B upgrade-command
```

| 验证项目 | 验证结果 |
| --- | --- |
| App A → App B | ✅ 通过 |
| App B → App A | ✅ 通过 |
| CRC32 错误拦截 | ✅ 通过 |
| 新固件启动确认 | ✅ 通过 |
| IWDG 异常复位与自动回滚 | ⏳ 待验证 |

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
