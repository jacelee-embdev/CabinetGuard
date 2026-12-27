**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · CM7 App A 接管中断并启动 FreeRTOS

[机柜卫士](../../README_zh.md)的 CM7 App A 由 [Bootloader](../01_Bootloader/README_zh.md) 引导，起始地址为 `0x08020000`。

## 本次关键变更与实现步骤

相较 V0.8.3（`009-bootloader-ota`），通过 STM32CubeMX 配置 I2C4 并生成 [i2c.c](CM7/Core/Src/i2c.c) 和 [i2c.h](CM7/Core/Inc/i2c.h)，新增支持 FreeRTOS 多任务互斥访问的 BL24C16F EEPROM 驱动。

### 1. EEPROM 驱动 · [bsp_eeprom.h](CM7/BSP/EEPROM/bsp_eeprom.h)

基于 STM32 HAL 库实现 BL24C16F EEPROM 驱动，存储容量为 2 KB，支持设备探测、跨块读取、跨页写入、写完成轮询、总线恢复及异常重试。

#### 1.1 关键数据类型

`eeprom_status_t` 表示 EEPROM 操作结果。

```c
typedef enum eeprom_status
{
    BSP_EEPROM_OK               =  0,  /* 操作成功或设备就绪     */
    BSP_EEPROM_NOT_READY        = -1,  /* I2C4 或 EEPROM 未就绪  */
    BSP_EEPROM_ARGUMENT         = -2,  /* 参数错误               */
    BSP_EEPROM_RANGE            = -3,  /* 访问地址或长度越界     */
    BSP_EEPROM_PROBE_FAILED     = -4,  /* 设备探测失败           */
    BSP_EEPROM_RECOVERY_FAILED  = -5,  /* 总线恢复失败           */
    BSP_EEPROM_BUSY             = -6,  /* I2C4 总线忙            */
    BSP_EEPROM_TIMEOUT          = -7,  /* 通信或写完成轮询超时   */
    BSP_EEPROM_READ_FAILED      = -8,  /* 数据读取失败           */
    BSP_EEPROM_WRITE_FAILED     = -9,  /* 数据写入失败           */
    BSP_EEPROM_CONTEXT          = -10, /* 运行环境异常           */
    BSP_EEPROM_MUTEX_CREATE     = -11, /* 互斥锁创建失败         */
    BSP_EEPROM_MUTEX_TAKE       = -12, /* 互斥锁获取失败         */
    BSP_EEPROM_MUTEX_GIVE       = -13, /* 互斥锁释放失败         */
} eeprom_status_t;
```

#### 1.2 公开接口

```c
/**
 * 初始化 EEPROM 驱动。
 *
 * 1. 调用 EEPROM_Lock() 获取访问权限。
 * 2. 清除就绪状态，检查 I2C4 句柄。
 * 3. 调用 HAL_I2C_IsDeviceReady() 探测设备，最多尝试 3 次。
 * 4. 收到应答后标记设备就绪。
 * 5. 调用 EEPROM_Unlock() 释放访问权限。
 */
eeprom_status_t EEPROM_Init(void);

/**
 * 查询驱动就绪状态。
 *
 * 1. 调用 EEPROM_Lock() 获取访问权限。
 * 2. 读取缓存状态，不发起 I2C 通信。
 * 3. 调用 EEPROM_Unlock() 释放访问权限，返回查询结果。
 */
eeprom_status_t EEPROM_IsReady(void);

/**
 * 恢复 I2C4 总线并重新探测 EEPROM。
 *
 * 1. 调用 EEPROM_Lock() 获取设备访问权限。
 * 2. 清除设备就绪状态，检查 I2C4 句柄。
 * 3. 调用 HAL_I2C_DeInit() 反初始化 I2C4 外设。
 * 4. 调用 MX_I2C4_Init() 重新初始化 I2C4。
 * 5. 调用 EEPROM_Probe() 重新探测设备，整个恢复过程最多尝试 2 次。
 * 6. 调用 EEPROM_Unlock() 释放访问权限。
 */
eeprom_status_t EEPROM_Recover(void);

/**
 * 从 EEPROM 指定地址连续读取数据。
 *
 * 1. 调用 EEPROM_Lock() 获取设备访问权限。
 * 2. 检查设备就绪状态、数据指针、起始地址及读取长度。
 * 3. 根据起始地址计算设备地址和块内地址。
 * 4. 按 256 字节块边界拆分读取请求。
 * 5. 调用 HAL_I2C_Mem_Read() 逐块读取数据。
 * 6. 通信异常时恢复总线，恢复成功后从起始地址重新读取一次。
 * 7. 调用 EEPROM_Unlock() 释放访问权限。
 */
eeprom_status_t EEPROM_Read(
                                    const uint16_t                      address,
                                    uint8_t * const                      p_data,
                                    const size_t                         length
                                                                              );

/**
 * 向 EEPROM 指定地址连续写入数据。
 *
 * 1. 调用 EEPROM_Lock() 获取设备访问权限。
 * 2. 检查设备就绪状态、数据指针、起始地址及写入长度。
 * 3. 根据起始地址计算设备地址和块内地址。
 * 4. 按 16 字节页边界拆分写入请求。
 * 5. 调用 HAL_I2C_Mem_Write() 逐页写入数据。
 * 6. 每页写入后轮询设备应答，等待内部写周期结束。
 * 7. 通信异常时恢复总线，恢复成功后从起始地址重新写入一次。
 * 8. 调用 EEPROM_Unlock() 释放访问权限。
 */
eeprom_status_t EEPROM_Write(
                                    const uint16_t                      address,
                                    const uint8_t * const                p_data,
                                    const size_t                         length
                                                                              );
```

#### 1.3 FreeRTOS 互斥访问机制

Bootloader 和 Application 使用相同的驱动源码。Application 在 [CM7 Makefile](Makefile/CM7/Makefile) 中启用 `EEPROM_RTOS_ENABLE`。启动时只需调用一次 `EEPROM_Init()`，调度器启动后的首次访问会创建静态互斥锁。

调度器运行时，[bsp_eeprom.c](CM7/BSP/EEPROM/bsp_eeprom.c) 在单次读写期间持续持锁，覆盖分段传输、写完成轮询、总线恢复和重试。

```c
/**
 * 创建静态互斥锁。
 *
 * 1. 在临界区检查锁句柄，已有锁则退出临界区并返回成功。
 * 2. 若其他任务正在创建，退出临界区并延时 1 Tick 后重试。
 * 3. 标记创建状态，退出临界区。
 * 4. 调用 xSemaphoreCreateMutexStatic() 创建互斥锁。
 * 5. 在临界区保存句柄，清除创建标记。
 */
static eeprom_status_t EEPROM_CreateMutex(void);

/**
 * 获取访问权限。
 *
 * 1. 拒绝中断上下文或中断受屏蔽时的访问。
 * 2. 调用 xTaskGetSchedulerState() 查询调度器状态。
 * 3. 调度器未启动时允许直接访问，挂起时拒绝访问。
 * 4. 调度器运行时调用 EEPROM_CreateMutex() 确保锁已创建。
 * 5. 调用 xSemaphoreTake() 获取互斥锁。
 */
static eeprom_status_t EEPROM_Lock(void);

/**
 * 释放访问权限。
 *
 * 1. 检查锁句柄，若已创建则调用 xSemaphoreGive() 释放。
 * 2. 释放失败时报告错误，否则返回原操作结果。
 */
static eeprom_status_t EEPROM_Unlock(const eeprom_status_t result);
```

## 构建与上板验证

先运行 `make -C Makefile/CM7`，再使用 VS Code 的 [Flash CM7, Debug CM7](.vscode/launch.json) 配置烧录。F5 不会重新编译。

EEPROM 驱动已完成以下上板验证。

| 验证项目 | 验证结果 |
| --- | --- |
| 调度器启动前设备探测及首字节读写 | 通过 |
| 全片 2 KB 读写及反码校验 | 通过 |
| 跨页、跨块及末字节读写 | 通过 |
| 参数、地址越界及运行环境检查 | 通过 |
| I2C4 总线恢复及数据保持 | 通过 |
| FreeRTOS 双线程并发读写 | 通过 |

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
