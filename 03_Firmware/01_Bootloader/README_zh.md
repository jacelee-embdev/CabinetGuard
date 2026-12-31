**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · CM7 分区引导与 CM4 BootStub

[机柜卫士](../../README_zh.md)上电后，CM7 Bootloader 先选择并启动 CM7 应用。随后，[CM7 应用](../02_Application/README_zh.md)选择 CM4 分区，由 [CM4 BootStub](CM4/01_BootStub/boot_stub.c) 跳转到对应的应用。

## 本次关键变更与实现步骤

本次沿用上一版的引导逻辑，Bootloader 源码未变。CM7 应用接收并校验固件，将待试启动分区写入 EEPROM。复位后，Bootloader 按该记录选择启动分区。

## CM7 如何选择启动分区

[Bootloader_Run()](CM7/01_APP/01_Bootloader/bootloader.c) 读取 [EEPROM 启动记录](CM7/01_APP/02_EEPROMPartitionMgr/eeprom_partition_mgr.c)，根据试启动状态选择分区，检查向量后跳转。

| 启动记录 | 本次启动行为 |
| --- | --- |
| 没有待试启动镜像 | 引导已确认的分区 |
| 新镜像仍有试启动机会 | 先更新剩余次数，再引导新分区。试启动期间原分区仍是已确认分区 |
| 两次试启动均未确认 | 下次复位时清除待启动标志，回退到原分区 |

新固件稳定运行至少 50 秒后，[CM7 看门狗任务](../02_Application/CM7/01_APP/02_Watchdog_Task/watchdog_task.c)将新分区写为已确认分区。复位后可从 RTT 日志查看 `Active slot`、`Pending slot` 和 `Boot trial`。

## CM4 如何启动

CM7 应用将目标地址写入 SRAM4 后释放 CM4。[CM4 入口](CM4/Core/Src/main.c)在 HAL 初始化前调用 `BootStub_Run()`。BootStub 检查请求标记、分区起点、初始栈指针和复位入口，设置 VTOR 和 MSP 后跳转。CM4 应用启动后写回应答并定期更新心跳。

BootStub 不输出日志。调试时可查看请求标记 `0x3800F010`、目标地址 `0x3800F014` 和执行状态 `0x3800F024`。

## 启动配置与分区

`BOOT0=0` 时，选项字节启用 `BCM7`、禁用 `BCM4`，两核启动地址分别指向下表的引导入口。

| [Flash 分区](CM7/02_System/Config/flash_layout.h) | CM7 起始地址 | CM4 起始地址 | 每核容量 |
| --- | --- | --- | ---: |
| Bootloader / BootStub | `0x08000000` | `0x08100000` | 128 KiB |
| App A | `0x08020000` | `0x08120000` | 384 KiB |
| App B | `0x080A0000` | `0x081A0000` | 384 KiB |

## 构建与实板验证

在 `03_Firmware/01_Bootloader` 目录执行以下命令，产物分别位于各核的 `build/` 目录。

```sh
make -C Makefile/CM4
make -C Makefile/CM7
```

实板已验证 CM7 双向切换、试启动失败回退和断电后重试。CM4 已验证分区跳转、启动应答及持续心跳。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
