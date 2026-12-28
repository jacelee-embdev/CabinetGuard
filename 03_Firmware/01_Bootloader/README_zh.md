**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · CM7 双分区引导与异常回滚

[机柜卫士](../../README_zh.md)的 Bootloader 在 CM7 上裸机运行，负责固件选择、试启动管理、异常回滚及[应用程序](../02_Application/README_zh.md)跳转。

## 本次关键变更与实现步骤

相较 V0.8.4（`009-bootloader-ota`），V0.8.5 将固定引导 App A 扩展为基于 EEPROM 启动记录的 A/B 双分区引导机制。

### 1. 工程架构与核心文件

```text
CM7/
├── 01_APP/                         应用业务层
│   ├── 01_Bootloader/
│   │   └── bootloader.c/.h         启动决策、环境清理及程序跳转
│   ├── 02_EEPROMPartitionMgr/
│   │   └── eeprom_partition_mgr.c/.h
│   │                               启动记录、双副本及试启动管理
│   └── 03_FlashPartitionMgr/
│       └── flash_partition_mgr.c/.h
│                                   Flash 分区查询及向量表检查
│
├── 02_System/                      系统配置层
│   └── Config/
│       ├── boot_config.h           启动交接标志及共享地址配置
│       ├── eeprom_layout.h         EEPROM 存储区域划分
│       └── flash_layout.h          Flash 分区地址及容量配置
│
├── 03_Middlewares_User/            中间件层
│   ├── 00_Port/
│   │   ├── Debug/                  调试输出及 RTT 初始化
│   │   ├── ElogInit/               EasyLogger 初始化
│   │   └── SystemView/             系统运行追踪适配
│   └── CRC/
│       └── crc.c/.h                CRC16、CRC32 数据校验
│
├── 04_BSP/                         板级支持层
│   ├── EEPROM/
│   │   └── bsp_eeprom.c/.h         外部 EEPROM 底层读写
│   ├── Flash/
│   │   └── bsp_flash.c/.h          内部 Flash 擦除、读写
│   └── MPU/
│       └── bsp_mpu.c/.h            内存访问属性配置
│
└── Core/                           STM32CubeMX 生成代码
```

### 2. 具体实现步骤

#### 2.1 实现 EEPROM 启动记录双副本管理

通过双副本、序列号及 CRC32 校验维护启动记录，保存分区状态、试启动次数及固件信息。

| 存储区域 | 起始地址 | 容量 |
| --- | --- | ---: |
| 启动记录副本 0 | `0x0000` | 256 B |
| 启动记录副本 1 | `0x0100` | 256 B |
| 用户数据区 | `0x0200` | 1536 B |

#### 2.2 实现 CM7 双分区启动选择

根据启动记录选择目标分区，检查待试固件长度及向量表合法性。

| 分区 | 起始地址 | 容量 |
| --- | --- | ---: |
| Bootloader | `0x08000000` | 128 KB |
| App A | `0x08020000` | 384 KB |
| App B | `0x080A0000` | 384 KB |

#### 2.3 实现试启动与异常回滚

引入 IWDG1 独立看门狗。试启动计数初值为 3，每次试启动前递减并保存。连续两次试启动未确认后，下次启动自动回滚至已确认分区。

#### 2.4 重构程序跳转流程

通过 `Bootloader_Run()` 统一管理启动记录读取、分区选择、运行环境清理及程序跳转。

## 调试提示

Bootloader 与 Application 共用 SRAM4 中 `0x38000000` 处的 RTT 控制块，保持程序跳转前后的调试输出连续。

## 构建与上板验证

在 Bootloader 工程根目录执行以下命令，将生成的固件烧录至 `0x08000000`。

```bash
make -C Makefile/CM7
```

| 验证项目 | 验证结果 |
| --- | --- |
| App A、App B 独立引导 | ✅ 通过 |
| EEPROM 启动记录读取 | ✅ 通过 |
| 双分区试启动切换 | ✅ 通过 |
| IWDG 异常复位与自动回滚 | ⏳ 待验证 |

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
