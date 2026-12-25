**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Bootloader · 校验并引导 CM7 App A

**[机柜卫士](../../README_zh.md) · Bootloader** 在 CM7 上裸机运行，复位后校验并引导 [App A](../02_Application/README_zh.md)。暂不支持整包校验、A/B 选择和回滚。

## 本次关键变更与实现步骤

相较 V0.8.1（`009-bootloader-ota`），CM7 在主循环前新增引导流程。

### 1. 在 [main.c](CM7/Core/Src/main.c) 接入引导流程

1. 注释 `DUAL_CORE_BOOT_SYNC_SEQUENCE`，跳过对 CM4 的等待和 HSEM0 唤醒操作。
2. 在 `SysInit` 用户代码区单独调用 `__HAL_RCC_HSEM_CLK_ENABLE()`，供 Debug 使用 HSEM1 保护日志输出。
3. 用 `Debug_RttInit()` 准备 RTT。打印跳转提示后调用 `Bootloader_JumpToApp()`。校验失败则记录错误码，留在 Bootloader。

### 2. 编写跳转模块

[boot_config.h](CM7/BSP/Bootloader/boot_config.h) 定义分区、栈顶和跳转标志。[boot_jump.h](CM7/BSP/Bootloader/boot_jump.h) 声明接口及错误码。[boot_jump.c](CM7/BSP/Bootloader/boot_jump.c) 实现以下四个函数。

**① `Bootloader_CheckContext()` —— 运行环境校验**

1. 检查 `IPSR = 0`，确保处于线程模式。
2. 检查 `CONTROL.nPRIV = 0`，确保处于特权模式。
3. 检查 `CONTROL.SPSEL = 0`，确保使用主栈 MSP。

**② `Bootloader_CheckVectors()` —— App 有效性校验**

1. 检查向量表首项的初始 MSP 是否等于栈顶 `0x20020000`。
2. 检查第二项复位向量的最低位是否为 1（Thumb 状态）。
3. 将最低位清零，检查 `Reset_Handler` 入口是否在 `[0x08020298, 0x08080000)`，排除向量表。

**③ `Bootloader_PrepareJump()` —— 跳转环境清理**

1. 停止 SysTick，复位已启用的 TIM2 和 USART1。
2. 禁用 NVIC 外部中断并清除挂起位，另清除 SysTick、PendSV 挂起位。
3. 关闭已启用的 D-Cache、I-Cache 和 MPU。

**④ `Bootloader_JumpToApp()` —— 跳转主流程**

1. 调用 ① 校验运行环境。
2. 读取 `0x08020000`、`0x08020004` 两个向量表项，交给 ② 校验。
3. 通过 `__disable_irq()` 屏蔽中断，调用 ③，清零 `BASEPRI`、`FAULTMASK` 和 `CONTROL`。
4. 向 SRAM4 的 `0x3800F020` 写入 `0xB00710AD`，将 `VTOR` 指向 App A。执行 `DSB`、`ISB` 后，用 `MSR MSP` 装载新栈顶，紧接着用 `BX` 跳到保留 Thumb 位的复位入口。成功后不返回。

### 3. 限定 [CM7 链接脚本](Makefile/CM7/stm32h757xx_flash_CM7.ld) 的 Flash 范围

保留 `ORIGIN = 0x08000000`，将 `LENGTH` 从 `1024K` 缩至 `128K`，避免占用 App A。

### 4. 更新 [CM7 Makefile](Makefile/CM7/Makefile)

在 `C_SOURCES` 加入 `../../CM7/BSP/Bootloader/boot_jump.c`，在 `C_INCLUDES` 加入 `-I../../CM7/BSP/Bootloader`。

## 排查记录 · 复位后日志回放与乱码

- **现象**　复位前正常，复位后不到 1 秒刷出时间戳达 74 秒的日志和乱码，随后恢复正常。
- **排查**　`freertos.c:123` 的 1 秒周期与新版的 5 秒周期不符，说明混入了旧记录。核对两个 ELF，RTT 控制块都在 `0x38000000`。两端先后调用 `SEGGER_RTT_Init()`，重置了共享读写偏移。
- **修复**　[Debug 模块](Common/Debug/debug.c) 改用 `Debug_IsRttInitialized()` 检查标识、通道数、通道 0 地址、容量及读写偏移。`Debug_RttInit()` 复用有效控制块，仅在无效时初始化并复检。

## 构建与上板验证

在本目录运行 `make -C Makefile/CM7`。用 VS Code 打开本目录，选择 [CabinetGuard - Flash CM7, Debug CM7](.vscode/launch.json)，F5 直接烧录已有的 `Makefile/CM7/build/STM32H757XIH6_CM7.elf`，不会重新编译。

两份 CM7 固件编译通过。上板复位后，跳转提示、App A 成功日志和 5 秒周期日志依次出现，无大量回放或乱码。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
