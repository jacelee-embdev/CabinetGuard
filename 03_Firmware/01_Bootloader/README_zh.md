**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · 校验并引导 CM7 App A

**[机柜卫士](../../README_zh.md) · Bootloader** 在 CM7 上裸机运行，校验并引导 [App A](../02_Application/README_zh.md)。当前固定启动 A，暂不支持试启动和回滚。

## 本次关键变更与实现步骤

相较 V0.8.2（`009-bootloader-ota`），新增双 Bank Flash 驱动、双核 A/B 分区管理和 CRC 中间件，独立配置分区布局与调试输出。

### 1. 内部 Flash 驱动 · [bsp_flash.h](CM7/04_BSP/Flash/bsp_flash.h)

支持 STM32H757 双 Bank 读取、编程和扇区擦除。擦写函数通过分散加载在 DTCM 中运行，支持超时检测、回读校验及关键区域保护。

#### 1.1 关键数据类型

`flash_status_t` 表示操作结果。

```c
typedef enum flash_status
{
    BSP_FLASH_OK         =   0,  /* 操作成功                                  */
    BSP_FLASH_ARGUMENT   =  -1,  /* 参数错误                                  */
    BSP_FLASH_RANGE      =  -2,  /* 越界或跨 Bank                             */
    BSP_FLASH_ALIGNMENT  =  -3,  /* 地址未按 32 字节对齐                      */
    BSP_FLASH_PROTECTED  =  -4,  /* 区域受保护                                */
    BSP_FLASH_BUSY       =  -5,  /* 驱动或硬件忙                              */
    BSP_FLASH_CONTEXT    =  -6,  /* 运行环境、DWT 或 Bank 映射异常            */
    BSP_FLASH_LOCK       =  -7,  /* 解锁或上锁失败                            */
    BSP_FLASH_TIMEOUT    =  -8,  /* 操作超时                                  */
    BSP_FLASH_HARDWARE   =  -9,  /* 控制器异常                                */
    BSP_FLASH_NOT_ERASED = -10,  /* 目标未擦除                                */
    BSP_FLASH_VERIFY     = -11,  /* 回读校验失败                              */
} flash_status_t;
```

#### 1.2 公开接口

```c
/**
 * 擦除指定 Bank 内的一个或多个连续扇区，包含首尾扇区。
 *
 * 1. 检查 Bank 编号、扇区编号及首尾顺序。
 * 2. 计算起始地址和总长度，检查整个擦除范围是否越界或涉及保护区。
 * 3. 调用 Flash_Begin() 获取驱动使用权。
 * 4. 逐扇区调用 Flash_Execute() 擦除，回读确认每个字节均为 0xFF。
 *    擦除或校验失败时停止处理后续扇区。
 * 5. 调用 Flash_End() 释放驱动使用权，返回操作结果。
 */
flash_status_t Flash_EraseSectors(
                                    uint32_t                               bank,
                                    uint32_t                       first_sector,
                                    uint32_t                        last_sector
                                                                              );

/**
 * 将指定长度的数据写入内部 Flash。
 *
 * 1. 检查数据指针是否为空，起始地址是否按 32 字节对齐。
 * 2. 检查写入长度是否为零，写入范围是否越界、跨 Bank 或涉及保护区。
 * 3. 检查源数据与目标写入区域是否重叠，目标范围包含末尾填充字节。
 * 4. 调用 Flash_Begin() 获取驱动使用权。
 * 5. 循环调用 Flash_WriteWord()，每次处理 32 字节，先确认目标已擦除。
 *    末尾不足部分填充 0xFF，跳过全为 0xFF 的块，其余块写入后回读校验。
 * 6. 调用 Flash_End() 释放驱动使用权，返回操作结果。
 */
flash_status_t Flash_Write(
                                    uint32_t                            address,
                                    const uint8_t * const                p_data,
                                    uint32_t                             length
                                                                              );

/**
 * 从内部 Flash 读取指定长度的数据到 RAM。
 *
 * 1. 检查目标缓冲区指针是否为空或指向内部 Flash。
 * 2. 检查读取长度是否为零，读取范围是否越界或跨 Bank。
 * 3. 调用 Flash_Begin() 获取驱动使用权。
 * 4. 从起始地址逐字节复制到缓冲区，无需按 32 字节对齐。
 * 5. 调用 Flash_End() 释放驱动使用权，返回成功状态。
 */
flash_status_t Flash_Read(
                                    uint32_t                            address,
                                    uint8_t * const                      p_data,
                                    uint32_t                             length
                                                                              );
```

### 2. 双核 A/B 分区管理 · [flash_partition.h](CM7/01_APP/FlashPartition/flash_partition.h)

引导时检查 CM7 App A 的初始栈顶和复位向量。向量检查不包含整包 CRC。

#### 2.1 关键数据类型

`flash_partition_t` 描述单个槽位。

```c
typedef enum flash_core
{
    FLASH_CORE_CM7 = 7,  /* CM7，Bank 1                                       */
    FLASH_CORE_CM4 = 4,  /* CM4，Bank 2                                       */
} flash_core_t;

typedef enum flash_slot
{
    FLASH_SLOT_A       =    0,  /* A 槽                                       */
    FLASH_SLOT_B       =    1,  /* B 槽                                       */
    FLASH_SLOT_INVALID = 0xFF,  /* 无效槽位                                   */
} flash_slot_t;

typedef enum flash_partition_status
{
    FLASH_PARTITION_OK          =  0,  /* 向量合法                            */
    FLASH_PARTITION_ERROR_SLOT  = -1,  /* 内核或槽位无效                      */
    FLASH_PARTITION_ERROR_MSP   = -2,  /* 初始栈顶不匹配                      */
    FLASH_PARTITION_ERROR_RESET = -3,  /* 复位入口或 Thumb 位无效             */
} flash_partition_status_t;

typedef struct flash_partition
{
    uint32_t               base;  /* 向量表基地址                             */
    uint32_t         size_bytes;  /* 容量（字节，含向量表）                   */
    uint32_t        initial_msp;  /* 预期初始栈顶                             */
    uint32_t               bank;  /* Bank 编号                                */
    uint32_t       first_sector;  /* 起始扇区（含）                           */
    uint32_t        last_sector;  /* 末尾扇区（含）                           */
} flash_partition_t;
```

#### 2.2 公开接口

```c
/**
 * 按内核和槽位查询只读分区信息。
 *
 * 1. 检查槽位是否为 A 或 B，无效时返回 NULL。
 * 2. 选择 CM7 或 CM4 分区表，返回对应表项的指针，内核无效时返回 NULL。
 */
const flash_partition_t *FlashPartition_GetInfo(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot
                                                                              );

/**
 * 根据内核和 Flash 地址反查所属槽位。
 *
 * 1. 调用 FlashPartition_GetInfo() 查询该内核的 A、B 两个槽位。
 * 2. 依次检查地址是否落在各槽位的基地址与容量范围内，命中即返回槽位。
 * 3. 两个槽位均未命中时返回 FLASH_SLOT_INVALID。
 */
flash_slot_t FlashPartition_SlotFromAddress(
                                    flash_core_t                           core,
                                    uint32_t                            address
                                                                              );

/**
 * 识别本核当前运行的应用槽位。
 *
 * 1. 取本核向量表 g_pfnVectors 的链接地址，反查所属槽位及分区信息。
 * 2. 仅当该地址等于槽位基地址时返回槽位，否则返回 FLASH_SLOT_INVALID。
 */
flash_slot_t FlashPartition_RunningSlot(void);

/**
 * 根据传入的运行槽位确定非活动槽位。
 *
 * 1. 运行在 A 槽时返回 B，运行在 B 槽时返回 A。
 * 2. 运行槽位未知时返回 FLASH_SLOT_INVALID。
 */
flash_slot_t FlashPartition_InactiveSlot(flash_slot_t running);

/**
 * 校验调用者提供的初始栈顶和复位向量。
 *
 * 1. 按内核和槽位查询分区信息，拒绝无效分区。
 * 2. 调用 FlashPartition_Validate() 核对初始栈顶，检查 Thumb 位，
 *    并确认复位入口位于向量表之后且未超出槽位。
 */
flash_partition_status_t FlashPartition_CheckVectors(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot,
                                    uint32_t                                msp,
                                    uint32_t                              reset
                                                                              );

/**
 * 直接从目标槽位读取并校验启动向量。
 *
 * 1. 查询分区信息，确认槽位有效后再访问 Flash。
 * 2. 从槽位基地址读取向量表前两项，得到初始栈顶和复位向量。
 * 3. 调用 FlashPartition_Validate() 校验栈顶、Thumb 位及复位入口范围。
 */
flash_partition_status_t FlashPartition_CheckSlot(
                                    flash_core_t                           core,
                                    flash_slot_t                           slot
                                                                              );
```

### 3. CRC 校验中间件 · [crc.h](CM7/03_Middlewares_User/CRC/crc.h)

`Calculate` 计算整段，`Update` 续算分片。

#### 3.1 关键数据类型

返回 `crc_status_t`，校验值写入 `p_crc`。

```c
typedef enum crc_status
{
    CRC_STATUS_OK       =  0,  /* 计算成功                                    */
    CRC_STATUS_ARGUMENT = -1,  /* 输入或输出指针无效                          */
} crc_status_t;
```

#### 3.2 公开接口

```c
/**
 * 一次性计算整段数据的 CRC-16/CCITT-FALSE。
 *
 * 1. 检查结果指针，长度非零时还需检查数据指针。
 * 2. 将初值设为 0xFFFF，调用 CRC_Update16CcittFalse() 处理整段数据。
 * 3. 计算成功后将校验值写入 *p_crc。
 */
crc_status_t CRC_Calculate16CcittFalse(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

/**
 * 按分片续算 CRC-16/CCITT-FALSE。
 *
 * 1. 检查结果指针，长度非零时还需检查数据指针。
 * 2. 从 *p_crc 读取上次校验值，首片使用 0xFFFF。
 * 3. 逐字节从高位向低位处理数据，使用多项式 0x1021。
 * 4. 将累计校验值写回 *p_crc，供下一片续算。
 */
crc_status_t CRC_Update16CcittFalse(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

/**
 * 一次性计算整段数据的 CRC-16/MODBUS。
 *
 * 1. 检查结果指针，长度非零时还需检查数据指针。
 * 2. 将初值设为 0xFFFF，调用 CRC_Update16Modbus() 处理整段数据。
 * 3. 计算成功后将校验值写入 *p_crc。
 */
crc_status_t CRC_Calculate16Modbus(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

/**
 * 按分片续算 CRC-16/MODBUS。
 *
 * 1. 检查结果指针，长度非零时还需检查数据指针。
 * 2. 从 *p_crc 读取上次校验值，首片使用 0xFFFF。
 * 3. 逐字节从低位向高位处理数据，使用多项式 0xA001。
 * 4. 将累计校验值写回 *p_crc，供下一片续算。
 */
crc_status_t CRC_Update16Modbus(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint16_t * const                      p_crc
                                                                              );

/**
 * 一次性计算整段数据的 CRC-32/ISO-HDLC。
 *
 * 1. 检查结果指针，长度非零时还需检查数据指针。
 * 2. 将空消息校验值设为 0，调用 CRC_Update32IsoHdlc() 处理整段数据。
 * 3. 计算成功后将校验值写入 *p_crc。
 */
crc_status_t CRC_Calculate32IsoHdlc(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint32_t * const                      p_crc
                                                                              );

/**
 * 按分片续算 CRC-32/ISO-HDLC。
 *
 * 1. 检查结果指针，长度非零时还需检查数据指针。
 * 2. 将 *p_crc 按位取反，恢复内部计算状态，首片传入的校验值为 0。
 * 3. 逐字节从低位向高位处理数据，使用多项式 0xEDB88320。
 * 4. 将结果按位取反后写回 *p_crc，供下一片续算。
 */
crc_status_t CRC_Update32IsoHdlc(
                                    const uint8_t * const                p_data,
                                    size_t                               length,
                                    uint32_t * const                      p_crc
                                                                              );
```

### 4. Flash 分区布局 · [flash_layout.h](CM7/02_System/Config/flash_layout.h)

每个 Bank 的扇区 0 用于固定入口，扇区 1～3 和 5～7 分别存放 A、B，扇区 4 预留。

#### 4.1 关键宏定义

```c
#define FLASH_PARTITION_SECTOR_BYTES (128U * 1024U)    /* 扇区大小            */
/* 单槽容量 */
#define FLASH_PARTITION_SLOT_BYTES   (3U * FLASH_PARTITION_SECTOR_BYTES)

#define FLASH_CM7_BOOT_BASE          (0x08000000U)     /* CM7 引导入口        */
#define FLASH_CM7_APP_A_BASE         (0x08020000U)     /* CM7 A 槽            */
#define FLASH_CM7_RESERVE_BASE       (0x08080000U)     /* CM7 预留区          */
#define FLASH_CM7_APP_B_BASE         (0x080A0000U)     /* CM7 B 槽            */
#define FLASH_CM7_INITIAL_MSP        (0x20020000U)     /* CM7 初始栈顶        */

#define FLASH_CM4_STUB_BASE          (0x08100000U)     /* CM4 Stub 入口       */
#define FLASH_CM4_APP_A_BASE         (0x08120000U)     /* CM4 A 槽            */
#define FLASH_CM4_RESERVE_BASE       (0x08180000U)     /* CM4 预留区          */
#define FLASH_CM4_APP_B_BASE         (0x081A0000U)     /* CM4 B 槽            */
#define FLASH_CM4_INITIAL_MSP        (0x10048000U)     /* CM4 初始栈顶        */
```

### 5. 调试输出配置 · [debug_config.h](CM7/03_Middlewares_User/Port/Debug/debug_config.h)

Debug 与 EasyLogger 共用日志开关，默认通过 RTT 输出。

#### 5.1 关键宏定义

```c
#define DEBUG_HSEM_ID     (1U)              /* 输出锁使用 HSEM1               */
#define DEBUG_OUTPUT_UART (0U)              /* 串口 USART1                    */
#define DEBUG_OUTPUT_RTT  (1U)              /* RTT 通道 0                     */

#ifndef DEBUG_OUTPUT_MODE
#define DEBUG_OUTPUT_MODE DEBUG_OUTPUT_RTT  /* 默认输出方式                   */
#endif

#ifndef DEBUG_LOG_ENABLE
#define DEBUG_LOG_ENABLE  (1U)              /* 默认开启日志                   */
#endif
```

## 调试提示

两端沿用 SRAM4 中 `0x38000000` 处的 RTT 控制块。`Debug_RttInit()` 仅在控制块无效时重新初始化，避免复位后重放旧日志。

## 构建与上板验证

先运行 `make -C Makefile/CM7`，再用 [Flash CM7, Debug CM7](.vscode/launch.json) 烧录。F5 不会重新编译。

上板复位后，CM7 从 `0x08000000` 引导至 `0x08020000`，App A 启动 FreeRTOS，每 5 秒输出 `System Running...`。CM4 保留 HSEM0 等待。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
