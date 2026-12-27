**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · 校验并引导 CM7 App A

**[机柜卫士](../../README_zh.md) · Bootloader** 在 CM7 上裸机运行，校验并引导 [App A](../02_Application/README_zh.md)。当前固定启动 A，暂不支持试启动和回滚。

## 本次关键变更与实现步骤

相较 V0.8.3（`009-bootloader-ota`），通过 STM32CubeMX 配置 I2C4 并生成 [i2c.c](CM7/Core/Src/i2c.c) 和 [i2c.h](CM7/Core/Inc/i2c.h)，新增 BL24C16F EEPROM 驱动，为后续双核固件启动状态管理提供非易失性存储支持。

### 1. EEPROM 驱动 · [bsp_eeprom.h](CM7/04_BSP/EEPROM/bsp_eeprom.h)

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
 * 1. 检查当前运行环境是否允许访问 EEPROM。
 * 2. 清除设备就绪状态，检查 I2C4 句柄。
 * 3. 调用 HAL_I2C_IsDeviceReady() 探测设备，最多尝试 3 次。
 * 4. 收到设备应答后更新就绪状态，返回初始化结果。
 */
eeprom_status_t EEPROM_Init(void);

/**
 * 查询 EEPROM 驱动的就绪状态。
 *
 * 1. 检查当前运行环境是否允许访问 EEPROM。
 * 2. 返回驱动内部保存的就绪状态，不发起 I2C 通信。
 */
eeprom_status_t EEPROM_IsReady(void);

/**
 * 恢复 I2C4 总线并重新探测 EEPROM。
 *
 * 1. 清除设备就绪状态，检查 I2C4 句柄。
 * 2. 调用 HAL_I2C_DeInit() 反初始化 I2C4 外设。
 * 3. 调用 MX_I2C4_Init() 重新初始化 I2C4。
 * 4. 调用 EEPROM_Probe() 重新探测设备并更新就绪状态。
 * 5. 恢复失败时重新尝试，最多执行 2 次。
 */
eeprom_status_t EEPROM_Recover(void);

/**
 * 从 EEPROM 指定地址连续读取数据。
 *
 * 1. 检查设备就绪状态、数据指针、起始地址及读取长度。
 * 2. 根据起始地址计算设备地址和块内地址。
 * 3. 按 256 字节块边界拆分读取请求。
 * 4. 调用 HAL_I2C_Mem_Read() 逐块读取数据。
 * 5. 通信异常时恢复总线，恢复成功后从起始地址重新读取一次。
 */
eeprom_status_t EEPROM_Read(
                                    const uint16_t                      address,
                                    uint8_t * const                      p_data,
                                    const size_t                         length
                                                                              );

/**
 * 向 EEPROM 指定地址连续写入数据。
 *
 * 1. 检查设备就绪状态、数据指针、起始地址及写入长度。
 * 2. 根据起始地址计算设备地址和块内地址。
 * 3. 按 16 字节页边界拆分写入请求。
 * 4. 调用 HAL_I2C_Mem_Write() 逐页写入数据。
 * 5. 每页写入后轮询设备应答，等待内部写周期结束。
 * 6. 通信异常时恢复总线，恢复成功后从起始地址重新写入一次。
 */
eeprom_status_t EEPROM_Write(
                                    const uint16_t                      address,
                                    const uint8_t * const                p_data,
                                    const size_t                         length
                                                                              );
```

## 调试提示

Bootloader 和 Application 共用 SRAM4 中 `0x38000000` 处的 RTT 控制块。`Debug_RttInit()` 仅在控制块无效时重新初始化，避免复位后重放旧日志。

## 构建与上板验证

先运行 `make -C Makefile/CM7`，再使用 VS Code 的 [Flash CM7, Debug CM7](.vscode/launch.json) 配置烧录。F5 不会重新编译。

上板复位后，CM7 从 `0x08000000` 引导至 `0x08020000`，App A 启动 FreeRTOS，每 5 秒输出 `System Running...`。

EEPROM 驱动已完成裸机编译验证，独立上板验证待完成。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
