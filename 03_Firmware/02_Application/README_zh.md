**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · 双核 A/B 升级与启动确认

[机柜卫士](../../README_zh.md)的 CM7、CM4 分别运行 FreeRTOS。两核可独立选择 A/B 分区，切换时整板复位。CM7 统一维护 EEPROM 启动记录并管理 IWDG1。

## 本次关键变更与实现步骤

相较 V0.8.5（`009-bootloader-ota`），本次将 CM7 本地升级扩展到 CM4，新增核间启动应答和运行心跳。

### 1. 工程架构与核心文件

#### 1.1 双核公共模块

```text
Common/
├── 01_APP/
│   ├── 01_EEPROMPartitionMgr/
│   │   └── eeprom_partition_mgr.c/.h                 记录读写与试启动管理
│   ├── 02_FlashPartitionMgr/
│   │   └── flash_partition_mgr.c/.h                  分区查询与向量校验
│   ├── 03_CM4BootIPC/cm4_boot_ipc.c/.h               启动请求与应答
│   └── 04_CM4HeartbeatIPC/
│       └── cm4_heartbeat_ipc.c/.h                    共享心跳计数
├── 02_System/Config/
│   ├── eeprom_layout.h                               EEPROM 地址与容量
│   └── flash_layout.h                                双核 Flash 分区
├── 03_Middlewares_User/
│   ├── 00_Port/
│   │   ├── Debug/
│   │   │   └── debug.c/.h                            调试输出与 RTT 初始化
│   │   ├── ElogInit/elog_init.c/.h                   日志初始化
│   │   └── SystemView/system_view.c/.h               系统追踪适配
│   ├── CRC/crc.c/.h                                  CRC16 与 CRC32
│   ├── EasyLogger/                                   日志库
│   ├── SEGGER_RTT/                                   调试通道
│   └── SystemView/                                   追踪库
├── 04_BSP/                                           预留
└── Src/
    └── system_stm32h7xx_dualcore_boot_cm4_cm7.c      向量表重定位
```

#### 1.2 CM7 应用模块

```text
CM7/
├── 01_APP/
│   ├── 01_OS_Init/os_init.c/.h                       创建业务任务
│   ├── 02_Watchdog_Task/watchdog_task.c/.h           双核监测与启动确认
│   ├── 03_Test_Task/test_task.c/.h                   RTT 命令与故障模拟
│   ├── 04_Firmware_Writer/firmware_writer.c/.h       分片写入与 CRC 校验
│   └── 05_CM4_Boot_Mgr/cm4_boot_mgr.c/.h             CM4 选区、确认与回滚
├── 02_System/                                        预留
├── 03_Middlewares_User/                              预留
├── 04_BSP/
│   ├── EEPROM/bsp_eeprom.c/.h                        EEPROM 读写与互斥
│   ├── Flash/bsp_flash.c/.h                          内部 Flash 擦写
│   ├── MPU/bsp_mpu.c/.h                              内存属性与缓存策略
│   └── Watchdog/bsp_watchdog.c/.h                    心跳、喂狗与复位原因
└── Core/
    ├── Inc/
    │   ├── main.h                                    入口声明
    │   ├── stm32h7xx_hal_conf.h                      HAL 配置
    │   └── FreeRTOSConfig.h                          内核与调度配置
    └── Src/
        ├── main.c                                    初始化外设并启动 CM4
        ├── freertos.c                                创建任务与默认任务心跳
        ├── i2c.c、iwdg.c                             I2C4 与 IWDG1
        ├── gpio.c、tim.c、usart.c                    引脚、定时器与串口
        ├── stm32h7xx_it.c                            中断处理
        ├── stm32h7xx_hal_msp.c                       HAL 底层初始化
        ├── stm32h7xx_hal_timebase_tim.c              HAL 时基
        └── syscalls.c、sysmem.c                      系统调用与堆管理
```

#### 1.3 CM4 应用模块

```text
CM4/
├── 01_APP/
│   ├── 01_OS_Init/os_init.c/.h                       创建心跳任务
│   └── 02_Heartbeat_Task/heartbeat_task.c/.h         周期更新共享计数
├── 02_System/                                        预留
├── 03_Middlewares_User/                              预留
├── 04_BSP/                                           预留
└── Core/
    ├── Inc/
    │   ├── main.h                                    入口声明
    │   ├── stm32h7xx_hal_conf.h                      HAL 配置
    │   └── FreeRTOSConfig.h                          内核与调度配置
    └── Src/
        ├── main.c                                    恢复中断并启动应用
        ├── freertos.c                                创建任务与启动应答
        ├── stm32h7xx_it.c                            中断处理
        ├── stm32h7xx_hal_msp.c                       HAL 底层初始化
        ├── stm32h7xx_hal_timebase_tim.c              HAL 时基
        └── syscalls.c、sysmem.c                      系统调用与堆管理
```

#### 1.4 工程配置、依赖与构建

```text
02_Application/
├── STM32H757XIH6.ioc                                 CubeMX 双核配置
├── Drivers/                                          CMSIS 与 HAL
├── Middlewares/Third_Party/FreeRTOS/                 实时内核与 CMSIS-RTOS 适配
├── Makefile/
│   ├── Makefile                                      双核构建入口
│   ├── CM7/
│   │   ├── Makefile                                  CM7 构建规则
│   │   ├── startup_stm32h757xx_CM7.s                 复位入口与向量表
│   │   ├── stm32h757xx_flash_CM7_slot_APP_A.ld       A 区链接
│   │   └── stm32h757xx_flash_CM7_slot_APP_B.ld       B 区链接
│   └── CM4/
│       ├── Makefile                                  CM4 构建规则
│       ├── startup_stm32h757xx_CM4.s                 复位入口与向量表
│       ├── stm32h757xx_flash_CM4_slot_APP_A.ld       A 区链接
│       └── stm32h757xx_flash_CM4_slot_APP_B.ld       B 区链接
└── .vscode/
    ├── tasks.json                                    构建任务
    └── launch.json                                   烧录与调试配置
```

### 2. 具体实现步骤

#### 2.1 独立构建四份固件

新增 CM4 两份链接脚本。两核均通过 `APP_SLOT` 选择分区，`SystemInit()` 将 VTOR 指向对应起点。

| 内核 | App A | App B |
| --- | --- | --- |
| CM7 | `0x08020000` | `0x080A0000` |
| CM4 | `0x08120000` | `0x081A0000` |

#### 2.2 启动并确认 CM4

1. CM7 根据 EEPROM 记录选区，将目标地址写入非缓存 SRAM4，清零心跳并释放 CM4。
2. [BootStub](../01_Bootloader/README_zh.md) 跳转后，CM4 应用打印版本、分区和向量地址，直接启动 FreeRTOS，跳过 STOP 和 HSEM0 等待。
3. CM4 默认任务发送一次 `Alive`。CM7 在 10 秒内收到且分区匹配时确认待试固件。CM7 自身仍需稳定运行 50 秒。

#### 2.3 持续监测双核运行状态

CM4 心跳任务每 2 秒更新一次共享计数。CM7 每 2 秒检查，计数超过 8 秒未更新就停止喂狗，由 IWDG1 复位整板。已确认的固件仍从原分区启动。

#### 2.4 通过 RTT 分核申请升级

预先烧录非活动区固件。CM7 校验长度、向量和 CRC32，通过后写入待试记录并复位。

| 命令 | 功能 |
| --- | --- |
| `status` | 查询双核分区和试启动次数 |
| `upgrade` / `upgrade_cm4` | 分别申请 CM7 / CM4 升级，参数为 `<分区> <字节数> <0xCRC32> <版本号>` |
| `fail` | 仅模拟 CM7 试启动卡死 |

## 构建与上板验证

在 Application 根目录执行 VS Code [Build All](.vscode/tasks.json)，四份 BIN 位于两核各自的 `build_A/` 和 `build_B/`。按上表地址烧录，现有 F5 配置仍指向旧产物。

单独构建 B 区并生成 CM7 的 RTT 命令。

```bash
make -C Makefile/CM4 APP_SLOT=B
make -C Makefile/CM7 APP_SLOT=B upgrade-command
```

| 双核实板验证 | 结果 |
| --- | --- |
| A/B 双向切换、拒绝错误 CRC 和非法向量 | ✅ 通过 |
| 确认前两次卡死后回滚、确认后卡死复位 | ✅ 通过 |
| 模拟半包后断电保留原分区、试启动断电后重试 | ✅ 通过 |

半包由 J-Link 模拟，恢复时重写完整固件。尚未接入网络 OTA 与断点续传，未验证单次 Flash 或 EEPROM 写入过程中掉电。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
