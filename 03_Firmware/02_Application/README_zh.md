**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · 双核 A/B 升级与启动确认

[机柜卫士](../../README_zh.md)的 CM7 和 CM4 分别运行 FreeRTOS。CM7 负责以太网通信、固件升级和双核启动管理。CM4 通过共享内存回报运行分区并发布心跳。网络 OTA 的升级对象为 CM7。

## 本次关键变更与实现步骤

CM7 沿用上一版的 W5500 TCP 连接，将回显测试替换为 SOIP v2.0 固件升级。

1. **配置与协议**　在 [ota_config.h](CM7/02_System/Config/ota_config.h) 定义包长和超时。[协议模块](CM7/01_APP/07_OTA/ota_protocol.c)负责组帧、解析和帧级 CRC16 校验。
2. **创建 OTA 任务**　[OS_Init()](CM7/01_APP/01_OS_Init/os_init.c) 初始化静态队列，创建独立的 [OTA 任务](CM7/01_APP/07_OTA/ota_task.c)。
3. **双向队列通信**　[网络任务](CM7/01_APP/06_Network_Task/network_task.c)独占 W5500，通过 `OTA_PostRx()` 投递数据，通过 `OTA_TakeTx()` 取出应答。
4. **管理升级会话**　[升级状态机](CM7/01_APP/07_OTA/ota_manager.c)通过 `GET_INFO` 报告目标分区，在 `BEGIN_SESSION` 时分配令牌。试启动期间拒绝新会话。
5. **擦除与写入**　[固件写入模块](CM7/01_APP/04_Firmware_Writer/firmware_writer.c)响应 `ERASE` 擦除非运行分区。`START_TRANSFER` 指定长度和 CRC32，`DATA` 每包最多 512 字节。镜像首 32 字节暂存于 RAM。
6. **校验、提交与复位**　`END_TRANSFER` 检查接收长度，`VERIFY` 校验镜像 CRC32。通过后写入首 32 字节，检查向量，在 EEPROM 中登记待试启动分区。应答发送完成后复位，最长等待 5 秒。
7. **实板验收**　用 [验收脚本](../../04_Tools/OTA/cm7_acceptance.py) 检查 A → B 和 B → A 两个方向的自动复位、试启动与确认。

## 构建 CM7 固件

先在 [network_config.h](CM7/02_System/Config/network_config.h) 核对开发板和上位机的网络配置。在 `03_Firmware/02_Application` 目录分别构建两个分区的固件。

```sh
make -C Makefile/CM7 APP_SLOT=A
make -C Makefile/CM7 APP_SLOT=B
```

| 当前运行 | 升级目标 | 选择的文件（相对 `Makefile/CM7/`） |
| --- | --- | --- |
| A | B · `0x080A0000` | `build_B/STM32H757XIH6_CM7_APP_B.bin` |
| B | A · `0x08020000` | `build_A/STM32H757XIH6_CM7_APP_A.bin` |

## 用 Qt 上位机升级

1. 在「OTA 升级」中选择 CM7 和 TCP，将监听端口设为 `NETWORK_TCP_PORT` 的值，点击「开始监听」。
2. 等待开发板主动连接，点击「读取设备信息」。按上表选择**目标分区**的 BIN，点击「升级」。
3. 上位机显示成功后，设备自动复位。保持供电 60 秒，再次读取设备信息。确认运行区和 EEPROM 活动区都已切换到新分区，待启动标志已清除。回退规则见 [Bootloader](../01_Bootloader/README_zh.md)。

## 实板验证结果

[验收记录](../../04_Tools/OTA/README.md)显示，设备拒绝了超容量、分区错误和 CRC32 错误的镜像。传输中断或部分写入后断电，设备仍能从已确认分区启动。测试期间 FreeRTOS 堆最低剩余 4,464 字节，OTA 任务栈采样时剩余 212 个 32 位字。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
