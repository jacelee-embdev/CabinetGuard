**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · CM7 App A 接管中断并启动 FreeRTOS

**[机柜卫士](../../README_zh.md) · Application** 由 [Bootloader](../01_Bootloader/README_zh.md) 引导，在 CM7 App A 分区启动 FreeRTOS。暂不涉及 CM4 引导、OTA 或试启动确认。

## 本次关键变更与实现步骤

相较 V0.8.1（`009-bootloader-ota`），App 改从 `0x08020000` 启动并接管中断。

### 1. 调整 [main.c](CM7/Core/Src/main.c) 的启动流程

1. 注释 `DUAL_CORE_BOOT_SYNC_SEQUENCE`，跳过对 CM4 的等待和 HSEM0 唤醒操作。
2. Bootloader 在跳转前屏蔽中断。在 `USER CODE BEGIN 1` 调用 `__enable_irq()` 清除 `PRIMASK`，恢复全局中断。
3. 在 `SysInit` 用户代码区单独调用 `__HAL_RCC_HSEM_CLK_ENABLE()`。Debug 仍需 HSEM1 保护输出。
4. 用 `Debug_RttInit()` 接管共享 RTT，再初始化 SystemView、Debug 和 EasyLogger。

### 2. 在 [SystemInit()](Common/Src/system_stm32h7xx_dualcore_boot_cm4_cm7.c) 重定位向量表

这一步在进入 `main()` 前执行。

1. 仅在同时定义 `CORE_CM7` 和 `APP_SLOT_A` 时启用 `USER_VECT_TAB_ADDRESS`。
2. 在 CM7 的 Flash 分支保留 `FLASH_BANK1_BASE`，把 `VECT_TAB_OFFSET` 改为 `0x00020000U`，使 `SCB->VTOR` 指向 `0x08020000`。
3. 读取 SRAM4 的 `0x3800F020`，匹配 `0xB00710AD` 时清零，再执行 `__DSB()` 和 `__ISB()`。该标志仅用于 CM7 的 Bootloader 与 App 交接，RTT 初始化独立判断。

### 3. 在 [freertos.c](CM7/Core/Src/freertos.c) 添加启动日志

将启动成功日志放在 `StartDefaultTask()` 的 `for (;;)` 之前，只打印一次。循环内先调用 `vTaskDelay(pdMS_TO_TICKS(5000U))`，再输出 `System Running...`，周期由 1 秒改为 5 秒。

### 4. 调整 [CM7 链接脚本](Makefile/CM7/stm32h757xx_flash_CM7.ld)

将 Flash 起点从 `0x08000000` 改为 `0x08020000`，长度从 `1024K` 改为 `384K`。

### 5. 更新 [CM7 Makefile](Makefile/CM7/Makefile)

在 `C_DEFS` 中加入 `-DAPP_SLOT_A`，启用 App A 的向量表重定位和跳转标志处理。

## 排查记录

### 1. 默认任务正常运行，启动日志却缺失

- **现象**　在 `main()` 调用 `log_i()` 看不到启动日志，去掉 VTOR 数值仍无输出。
- **排查**　[EasyLogger 适配层](Middlewares_User/EasyLogger/port/elog_port.c) 在 `elog_port_init()` 中调用 `xSemaphoreCreateMutex()`。创建互斥量会进入 FreeRTOS 临界区，调度前 `BASEPRI` 可能保持非零。此时 `elog_port_output_lock()` 跳过取锁，`elog_port_output()` 仍调用 `Debug_Write()`。`Debug_Lock()` 读到非零 `BASEPRI` 就直接返回失败，`Debug_Write()` 返回 `-1`，适配层丢弃该条日志。这条路径未进入 HSEM1 超时等待。
- **修复**　保留 `main()` 中的 `Elog_Init()`，只把启动日志移到默认任务入口，确保调度器已运行。

### 2. 复位后旧日志集中刷出并伴随乱码

- **现象**　不到 1 秒刷出时间戳达 74 秒的日志，随后恢复正常。旧日志来自 `freertos.c:123`，间隔 1 秒，当前日志来自第 127 行，间隔 5 秒。
- **排查**　两个工程共用 SRAM4 中的 RTT 控制块，却先后调用 `SEGGER_RTT_Init()`，重置了读写偏移，导致读取旧数据。
- **修复**　两端统一调用 [Debug_RttInit()](Common/Debug/debug.c)。`Debug_IsRttInitialized()` 检查标识、通道数、通道 0 地址、容量和读写偏移。有效时保留读写位置，无效时初始化并复检。

## 构建与上板验证

在本目录运行 `make -C Makefile/CM7`。用 VS Code 打开本目录，选择 [CabinetGuard - Flash CM7, Debug CM7](.vscode/launch.json)，F5 直接烧录已有的 `Makefile/CM7/build/STM32H757XIH6_CM7.elf`，不会重新编译。

两份 CM7 固件烧录后复位，日志顺序正常，未再出现大量回放或乱码。

```text
Bootloader: Jumping to App A...
CM7 Bootloader jumped to App A successfully.
[5.000] System Running...
[10.000] System Running...
```

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
