**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · 双核 A/B 升级与启动确认

[机柜卫士](../../README_zh.md)的 CM7 和 CM4 分别运行 FreeRTOS，各有 A/B 两个应用分区。CM7 的[网络任务](CM7/01_APP/06_Network_Task/network_task.c)通过 W5500 主动连接 Qt 上位机，[OTA 任务](CM7/01_APP/07_OTA/ota_task.c)处理 SOIP v2.0 请求。一次只升级一个内核，整机复位后另一核仍从原分区启动。

## 本次关键变更与实现步骤

相较于 `main` 上仅支持 CM7 网络升级的版本，本次增加了 CM4 网络升级和跨核擦写保护。

1. **选择目标。** [OTA 管理器](CM7/01_APP/07_OTA/ota_manager.c) 根据 `GET_INFO` 选择内核，在 `BEGIN_SESSION` 锁定备用分区。任一核试启动期间，新会话返回 `Device busy`。
2. **暂停 CM4。** [协调器](CM7/01_APP/07_OTA/ota_coordinator.c) 通过 SRAM4 请求停核。[CM4 停核任务](CM4/01_APP/03_Hold_Task/hold_task.c) 在 [SRAM](Common/01_APP/05_CM4HoldIPC/cm4_hold_ipc.c) 中应答并进入 STOP。看门狗暂缓检查 CM4 心跳，停核上限为 120 秒。
3. **写入 Bank 2。** [写入模块](CM7/01_APP/04_Firmware_Writer/firmware_writer.c) 核实停核许可，擦除 CM4 备用区，检查首包向量，CRC32 通过后补写首 32 字节。
4. **恢复与提交。** CM7 用 HSEM0 唤醒 CM4，收到恢复应答后才向 EEPROM 提交待试记录。取消或断线也会释放停核请求。恢复失败时停止喂 IWDG1。

## 构建与启动

在 VS Code 打开 `03_Firmware/02_Application`，运行 [Build All](.vscode/tasks.json) 构建四份 BIN。单独构建 CM4 A 区可执行 `make -C Makefile/CM4 APP_SLOT=A`。产物位于各核 Makefile 目录的 `build_A/`、`build_B/`。当前 F5 指向旧 ELF。

旧版迁移前先备份 Flash 和 EEPROM，按[分区表](../01_Bootloader/README_zh.md)本地烧录支持双核 OTA 的 CM7 和支持停核的 CM4 应用。保持 BCM4 关闭。CM7 Bootloader 选择 CM7 分区，CM7 应用选择 CM4 分区并启动 CM4，BootStub 执行跳转。

## Qt OTA 实板验收

按 [network_config.h](CM7/02_System/Config/network_config.h) 的 `NETWORK_HOST` 和 `NETWORK_TCP_PORT` 配置电脑和 TCP 监听。连接后选择目标核，读取设备信息，按目标地址选择 BIN。选错文件可能擦除备用区。

升级后等待自动复位，看到 RTT 确认日志再继续。2026-12-31 使用 Qt 上位机和 W5500 完成四次升级。

| 切换 | 目标地址 | 实测确认日志 | 另一核 |
| --- | --- | --- | --- |
| CM4 B → A | `0x08120000` | `[2.126] CM4 APP A confirmed.` | CM7 A |
| CM4 A → B | `0x081A0000` | `[2.126] CM4 APP B confirmed.` | CM7 A |
| CM7 A → B | `0x080A0000` | `[50.090] Confirmed CM7 APP B.` | CM4 B |
| CM7 B → A | `0x08020000` | `[50.090] Confirmed CM7 APP A.` | CM4 B |

[CM4 启动管理器](CM7/01_APP/05_CM4_Boot_Mgr/cm4_boot_mgr.c) 核对 Alive 应答和分区。[看门狗任务](CM7/01_APP/02_Watchdog_Task/watchdog_task.c) 每 2 秒检查一次，CM7 健康运行至少 50 秒后确认。连续两次试启动未确认，下次启动回滚。

实板还验证了连续 8 次交替升级、双核启动失败回滚、断线、CRC 错误及 CM4 接收 8 KiB 后断电恢复。本轮未单测会话空闲超时、单次编程期间断电和长期耐久性。早期出现过 CM4 启动应答超时，原因待查。收尾构建仅修改了版本字符串，未重新上板。CM4 仍有 RWX 链接警告。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
