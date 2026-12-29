**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · CM7 分区引导与 CM4 BootStub

[机柜卫士](../../README_zh.md)复位后，CM7 Bootloader 选择并引导 CM7 应用。[CM7 Application](../02_Application/README_zh.md) 选择 CM4 分区，释放 CM4 并等待启动应答。

## 本次关键变更与实现步骤

本次沿用 v0.8.6 的双核引导方案。本工程没有新增文件或 API。W5500 初始化、TCP 收发与重连均由 CM7 应用负责。

### 工程结构

| 目录 | 核心文件与职责 |
| --- | --- |
| `Common/Src/` | 双核系统初始化与向量表配置 |
| `CM7/01_APP/` | `bootloader.c/.h` 选择并跳转至 CM7 应用。`eeprom_partition_mgr.c/.h` 维护启动记录双副本和试启动计数，`flash_partition_mgr.c/.h` 供两核查询分区、检查向量 |
| `CM7/02_System/Config/` | `boot_config.h`、`eeprom_layout.h`、`flash_layout.h` 定义交接标记和存储布局 |
| `CM7/03_Middlewares_User/` | CRC、EasyLogger、SEGGER RTT 与 SystemView |
| `CM7/04_BSP/` | EEPROM、内部 Flash、MPU 与缓存配置 |
| `CM4/01_BootStub/` | `boot_stub.c/.h` 校验 CM7 应用发来的请求，跳转到指定 CM4 分区 |
| `CM7/Core/`、`CM4/Core/`、`Drivers/` | 两核入口、外设初始化、中断和 HAL |
| `Makefile/`、`.vscode/` | 两核启动文件、链接脚本、构建与调试配置 |

## 启动入口与分区

[CM4 链接脚本](Makefile/CM4/stm32h757xx_flash_CM4.ld) 将 BootStub 限制在 Bank 2 的首个扇区。[CM4 Makefile](Makefile/CM4/Makefile) 同时编译 BootStub 和 Flash 分区管理模块。

| 分区 | CM7 起始地址 | CM4 起始地址 | 每核容量 |
| --- | --- | --- | ---: |
| Bootloader / BootStub | `0x08000000` | `0x08100000` | 128 KB |
| App A | `0x08020000` | `0x08120000` | 384 KB |
| App B | `0x080A0000` | `0x081A0000` | 384 KB |

在 STM32CubeProgrammer 的 Option Bytes 中勾选 `BCM7`，取消勾选 `BCM4`。当 `BOOT0=0` 时，两核启动地址分别指向上表的引导入口。

**CM7 选区。** [Bootloader_Run()](CM7/01_APP/01_Bootloader/bootloader.c) 读取 EEPROM，检查试启动记录和目标向量。若 CM4 已使能，日志会给出警告。正常情况下，CM7 应用写好 SRAM4 请求后才释放 CM4。

**CM4 跳转。** [CM4 main.c](CM4/Core/Src/main.c) 在 HAL 初始化前调用 [BootStub_Run()](CM4/01_BootStub/boot_stub.c)。BootStub 读取并清除请求标记，检查分区起点、初始栈指针和复位入口。校验通过后设置 VTOR、装载 MSP 并跳转。失败时将错误码写入 SRAM4 并等待复位。CM4 重试和回滚由 CM7 应用管理。

## 调试提示

两工程共用 RTT 控制块 `0x38000000`。BootStub 不初始化日志，可读取请求标记 `0x3800F010`、目标地址 `0x3800F014` 和执行状态 `0x3800F024` 排查启动问题。

## 构建与上板验证

在 Bootloader 根目录执行以下命令。

```bash
make -C Makefile/CM4
make -C Makefile/CM7
```

两份 ELF 分别位于各核的 `build/`。在 VS Code 选择 [Flash CM4 + CM7, Debug CM7](.vscode/launch.json) 后按 F5 烧录。该配置不会自动构建。

| v0.8.6 联合验证项目 | 结果 |
| --- | --- |
| CM7 引导及 CM4 BootStub 跳转至各自 A/B 区 | ✅ 通过 |
| 连续两次试启动未确认，下次启动回滚到已确认分区 | ✅ 通过 |
| 试启动断电后按剩余次数重试 | ✅ 通过 |

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
