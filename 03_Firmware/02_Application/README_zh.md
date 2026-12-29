**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · 双核 A/B 升级与启动确认

[机柜卫士](../../README_zh.md)的 CM7、CM4 各运行一套 FreeRTOS。CM7 管理两核启动和以太网，CM4 通过共享 RAM 应答并报告心跳。

## 本次关键变更与实现步骤

相较 v0.8.6，CM7 应用新增 W5500 驱动和 TCP 客户端。开发板主动连接电脑并回显数据。网络 OTA 尚未接入。

### 工程结构

| 目录 | 职责 |
| --- | --- |
| `Common/` | 分区、核间通信、CRC、日志与追踪 |
| `CM7/01_APP/` | 创建任务、启动 CM4、确认固件、喂狗、网络通信与 RTT 调试 |
| `CM7/02_System/` | 网络参数 |
| `CM7/03_Middlewares_User/` | WIZnet ioLibrary |
| `CM7/04_BSP/` | EEPROM、Flash、MPU、看门狗与 W5500 |
| `CM4/01_APP/` | 创建心跳任务并更新共享计数 |
| 两核 `Core/`、`Drivers/`、`Middlewares/` | 启动、外设、HAL 与 FreeRTOS |
| `Makefile/`、`.vscode/` | 双核 A/B 链接、构建与调试 |

### 新增文件与公开接口

网络任务独占 W5500 和 Socket 0。`test_task.c` 只转发 RTT 请求。

**任务与配置**

| 文件组 | 公开接口与用途 |
| --- | --- |
| [network_task.c/.h](CM7/01_APP/06_Network_Task/network_task.h) | `OS_Init()` 创建任务，入口 `Network_TaskEntry()` 负责初始化、等待链路、建连、收发和重试。`network_state_t` 定义各状态 |
| `network_task.h` 测试接口 | `Network_InitQueue()` 创建队列，成功返回 1。`Network_Post(command)` 非阻塞投递 `network_command_t`，1 表示入队，0 表示失败 |
| `network_config.h` | 仅提供宏。`NETWORK_IP`、`NETWORK_MAC`、`NETWORK_MASK`、`NETWORK_GATEWAY` 配置板端，`NETWORK_HOST`、`NETWORK_TCP_PORT` 指定服务器，`NETWORK_RETRY_MS` 默认 3000 ms |

**[bsp_w5500.c/.h](CM7/04_BSP/W5500/bsp_w5500.h) · 芯片与链路**

| 接口 | 用途 |
| --- | --- |
| `W5500_Init(&version)` | 复位芯片、注册 SPI 回调、检查芯片 ID、分配 Socket 缓冲区。会断开已有连接 |
| `W5500_ReadVersion(&version)` | 不复位，核对 `VERSIONR` 是否为 `0x04` |
| `W5500_ConfigureNetwork()` | 写入并回读静态网络参数，允许 Ping。未插网线也可成功 |
| `W5500_ReadNetwork(&info)` | 用 `w5500_network_t` 返回 MAC、IP、掩码、网关与链路状态 |
| `W5500_ReadLink(&up)` | 读取 PHY，`up=1` 表示已连接，`0` 表示断开 |
| `W5500_BeginIO()`、`W5500_IOStatus()` | 供 BSP 内部检查调用环境、清除上次结果和读取本次首个 SPI 错误 |

**[bsp_w5500_tcp.c/.h](CM7/04_BSP/W5500/bsp_w5500_tcp.h) · 非阻塞 TCP 客户端**

| 接口 | 用途 |
| --- | --- |
| `W5500TCP_Connect()` | 向配置的服务器发起连接 |
| `W5500TCP_Poll()` | 检查链路、握手、发送完成及超时。连接空闲时也需轮询 |
| `W5500TCP_Send(data, length)` | 返回提交字节数，未发完的部分须重试。提交成功不代表对端已收到 |
| `W5500TCP_Receive(data, capacity)` | 返回实际读入的字节数 |
| `W5500TCP_Close()` | 关闭 Socket，丢弃剩余数据。网络任务决定何时重连 |

收发接口返回正数表示字节数，0 表示暂时无进展。其他 BSP 接口返回 `w5500_status_t`，0 表示成功，连接或轮询返回 1 表示握手中。负数表示异常或对端关闭。

**WIZnet 与 STM32 驱动**

| 新增文件组 | 作用 |
| --- | --- |
| [wizchip_conf.c/.h](CM7/03_Middlewares_User/WIZnet/wizchip_conf.h) | `reg_wizchip_*_cbfunc()` 注册回调，`wizchip_init()` 分配缓冲区，`ctlwizchip()` 和 `ctlnetwork()` 访问芯片与网络配置 |
| [w5500.c/.h](CM7/03_Middlewares_User/WIZnet/w5500.h) | `getVERSIONR()`、`getSn_SR()`、`getSn_IR()` 读取芯片 ID、套接字状态与中断标志 |
| [socket.c/.h](CM7/03_Middlewares_User/WIZnet/socket.h) | `socket()`、`connect()`、`send()`、`recv()`、`close()` 操作硬件套接字 |
| [spi.c/.h](CM7/Core/Inc/spi.h) | CubeMX 生成 `MX_SPI1_Init()` 和句柄 `hspi1`，配套 ST 的 `stm32h7xx_hal_spi.c/.h`、`stm32h7xx_hal_spi_ex.c/.h` 与 `stm32h7xx_ll_spi.h` |

## 构建与验证

在 Application 目录执行 [Build All](.vscode/tasks.json) 构建四份镜像，或单独构建 CM7 B 区。

```bash
make -C Makefile/CM7 APP_SLOT=B
```

| 内核 | `build_A/` | `build_B/` |
| --- | --- | --- |
| CM7 | `0x08020000` | `0x080A0000` |
| CM4 | `0x08120000` | `0x081A0000` |

按[分区表](../01_Bootloader/README_zh.md)烧录对应 BIN。现有 F5 指向旧 ELF。两核启动日志仍显示 `v0.8.6`。

CM7 A/B 均已构建。实板验证了 Ping、TCP 回显、拔插网线和重启服务器后的自动重连。精简 RTT 命令后已编译并模拟测试。测试中曾出现 CM4 启动应答超时，原因待查。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
