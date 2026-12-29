**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · CM7 分区引导与 CM4 BootStub

[机柜卫士](../../README_zh.md)复位后，CM7 Bootloader 先选择并引导 CM7 应用。随后由 [CM7 Application](../02_Application/README_zh.md) 选择 CM4 分区，启动 CM4 BootStub 并等待应用应答。

## 本次关键变更与实现步骤

相较 V0.8.5（`009-bootloader-ota`），本次为 CM4 增加固定引导入口，支持按 CM7 应用指定的地址跳转到 App A 或 App B。

### 1. 工程架构与核心文件

#### 1.1 公共启动代码

```text
Common/
└── Src/
    └── system_stm32h7xx_dualcore_boot_cm4_cm7.c      双核系统初始化
```

#### 1.2 CM7 引导模块

```text
CM7/
├── 01_APP/
│   ├── 01_Bootloader/bootloader.c/.h                 CM7 选区、清理与跳转
│   ├── 02_EEPROMPartitionMgr/
│   │   └── eeprom_partition_mgr.c/.h                 启动记录双副本与试启动计数
│   └── 03_FlashPartitionMgr/
│       └── flash_partition_mgr.c/.h                  双核共用的分区查询与向量检查
├── 02_System/Config/
│   ├── boot_config.h                                 引导交接标记
│   ├── eeprom_layout.h                               EEPROM 地址与容量
│   └── flash_layout.h                                双核 Flash 分区
├── 03_Middlewares_User/
│   ├── 00_Port/
│   │   ├── Debug/
│   │   │   ├── debug.c/.h                            调试输出与 RTT 初始化
│   │   │   └── debug_config.h                        调试配置
│   │   ├── ElogInit/elog_init.c/.h                   日志初始化
│   │   └── SystemView/system_view.c/.h               系统追踪适配
│   ├── CRC/crc.c/.h                                  CRC16 与 CRC32
│   ├── EasyLogger/                                   日志库
│   ├── SEGGER_RTT/                                   调试通道
│   └── SystemView/                                   追踪库
├── 04_BSP/
│   ├── EEPROM/bsp_eeprom.c/.h                        EEPROM 读写
│   ├── Flash/bsp_flash.c/.h                          内部 Flash 擦写
│   └── MPU/bsp_mpu.c/.h                              内存属性与缓存策略
└── Core/
    ├── Inc/
    │   ├── main.h                                    入口声明
    │   └── stm32h7xx_hal_conf.h                      HAL 配置
    └── Src/
        ├── main.c                                    裸机初始化与引导入口
        ├── i2c.c、iwdg.c                             I2C4 与 IWDG1
        ├── gpio.c、tim.c、usart.c                    引脚、定时器与串口
        ├── stm32h7xx_it.c                            中断处理
        ├── stm32h7xx_hal_msp.c                       HAL 底层初始化
        └── syscalls.c、sysmem.c                      系统调用与堆管理
```

#### 1.3 CM4 引导模块

```text
CM4/
├── 01_BootStub/boot_stub.c/.h                        校验请求与向量，跳转或报错
└── Core/
    ├── Inc/
    │   ├── main.h                                    入口声明
    │   └── stm32h7xx_hal_conf.h                      HAL 配置
    └── Src/
        ├── main.c                                    进入 BootStub
        ├── stm32h7xx_it.c                            中断处理
        ├── stm32h7xx_hal_msp.c                       HAL 底层初始化
        └── syscalls.c、sysmem.c                      系统调用与堆管理
```

#### 1.4 工程配置、依赖与构建

```text
01_Bootloader/
├── STM32H757XIH6.ioc                                 CubeMX 双核配置
├── Drivers/                                          CMSIS 与 HAL
├── Makefile/
│   ├── Makefile                                      双核构建入口
│   ├── CM7/
│   │   ├── Makefile                                  CM7 构建规则
│   │   ├── startup_stm32h757xx_CM7.s                 复位入口与向量表
│   │   └── stm32h757xx_flash_CM7.ld                  Bootloader 链接
│   └── CM4/
│       ├── Makefile                                  CM4 构建规则
│       ├── startup_stm32h757xx_CM4.s                 复位入口与向量表
│       └── stm32h757xx_flash_CM4.ld                  BootStub 链接
└── .vscode/
    ├── tasks.json                                    构建任务
    └── launch.json                                   烧录与调试配置
```

### 2. 具体实现步骤

#### 2.1 固定 CM4 引导入口

[CM4 链接脚本](Makefile/CM4/stm32h757xx_flash_CM4.ld) 将 BootStub 限制在 Bank 2 的首个扇区。[CM4 Makefile](Makefile/CM4/Makefile) 同时编译 BootStub 和 Flash 分区管理模块。

| 分区 | CM7 起始地址 | CM4 起始地址 | 每核容量 |
| --- | --- | --- | ---: |
| Bootloader / BootStub | `0x08000000` | `0x08100000` | 128 KB |
| App A | `0x08020000` | `0x08120000` | 384 KB |
| App B | `0x080A0000` | `0x081A0000` | 384 KB |

#### 2.2 由 CM7 应用控制 CM4 启动时机

在 STM32CubeProgrammer 的 Option Bytes 中勾选 `BCM7`，取消勾选 `BCM4`。当 `BOOT0=0` 时，两核启动地址分别指向上表的引导入口。

[Bootloader_Run()](CM7/01_APP/01_Bootloader/bootloader.c) 检测到 CM4 已使能时输出警告。CM7 应用写好 SRAM4 启动请求后才释放 CM4，CM4 无需再进入 STOP 等待 HSEM0 唤醒。

#### 2.3 校验请求并跳转

[CM4 main.c](CM4/Core/Src/main.c) 在 HAL 初始化前调用 [BootStub_Run()](CM4/01_BootStub/boot_stub.c)。

1. 读取并清除请求标记，检查目标地址是否为 CM4 的 A 或 B 区起点。
2. 校验初始栈指针和复位入口，设置 VTOR、装载 MSP，跳转至应用。
3. 若检查失败，将错误码写入 SRAM4 并等待复位。BootStub 不修改 EEPROM，重试和回滚由 CM7 应用管理。

## 调试提示

两工程共用 RTT 控制块 `0x38000000`。BootStub 不初始化日志，可读取请求标记 `0x3800F010`、目标地址 `0x3800F014` 和执行状态 `0x3800F024` 排查启动问题。

## 构建与上板验证

在 Bootloader 根目录执行以下命令。

```bash
make -C Makefile/CM4
make -C Makefile/CM7
```

两份 ELF 分别位于各核的 `build/`。在 VS Code 选择 [Flash CM4 + CM7, Debug CM7](.vscode/launch.json) 后按 F5 烧录。该配置不会自动构建。

| 联合验证项目 | 结果 |
| --- | --- |
| CM7 引导及 CM4 BootStub 跳转至各自 A/B 区 | ✅ 通过 |
| 连续两次试启动未确认，下次启动回滚到已确认分区 | ✅ 通过 |
| 试启动断电后按剩余次数重试 | ✅ 通过 |

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
