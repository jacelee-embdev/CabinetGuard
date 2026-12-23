**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 CM7 与 CM4 共用 USART1 日志模板

## 工程用途

[机柜卫士](../../README_zh.md)的双核应用固件，可在同一串口终端查看两核日志。

[CubeMX 工程](STM32H757XIH6.ioc)使用 STM32CubeMX 6.16.1 和 STM32CubeH7 V1.12.1。CM7 主频为 480 MHz，CM4 为 240 MHz。双核架构见 [ST AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf)。

## 本次关键变更与实现步骤

在 `003-cm7-usart1-printf-redirection` 的基础上，新增 CM4 日志输出，两核通过硬件信号量 HSEM1 共用 USART1。

1. **新增 Debug 模块**。在 `Common/Debug/` 下创建 [debug.c](Common/Debug/debug.c) 和 [debug.h](Common/Debug/debug.h)，将源文件和头文件路径加入两核的 Makefile。
2. **保护串口初始化**。CM7 先获取 HSEM1，再通过 HSEM0 唤醒 CM4。初始化 [USART1](CM7/Core/Src/usart.c) 并调用 `Debug_Init()` 后才释放 HSEM1，防止 CM4 提前发送。
3. **使能 CM4 的串口时钟**。CM4 在 `Debug_Init()` 中调用 `__HAL_RCC_C2_USART1_CLK_ENABLE()`。GPIO 和串口参数仍由 CM7 配置。
4. **共用串口发送函数**。移除 CM7 的 `__io_putchar()`，在公共模块中重写 `_write()`。它调用 `Debug_Write()` 获取 HSEM1，逐字节写入 `USART1->TDR`，等发送完成（`TC` 置位）后释放 HSEM1。
5. **测试双核串口打印**。两核在主循环中按不同间隔打印各自的前缀。以下省略日志开关和错误处理。

   **[CM7](CM7/Core/Src/main.c)**

   ```c
   printf("[CM7] System Running...\r\n");
   HAL_Delay(1000U);
   ```

   **[CM4](CM4/Core/Src/main.c)**

   ```c
   printf("[CM4] System Running...\r\n");
   HAL_Delay(500U);
   ```

## 日志使用说明

- 每核为 `stdout` 设置 128 字节行缓冲。HSEM1 保护一次 `Debug_Write()`。一次 `printf()` 可能分多次写入。为避免两核日志交错，可先格式化整条日志，再调用一次 `Debug_Write()`。
- 打印时需开启中断并保持 HAL 时基运行。获取 HSEM1 超时为 100 ms，每次等待串口标志超时为 5 ms。发送超时可能只输出半行。
- 关闭日志时，将 `debug.h` 中的 `DEBUG_LOG_ENABLE` 设为 `0U`，重新构建并烧录两核。

## 构建和烧录

CM4 编译选项和启动文件均已改为 `cortex-m4`。将 GNU Make 和 Arm GNU Toolchain 加入 `PATH`，在本目录通过[总 Makefile](Makefile/Makefile) 构建两核。

```sh
make -C Makefile
```

| 核心 | 输出文件名（不含扩展名） | Flash 起始地址 |
|---|---|---|
| [CM7](Makefile/CM7/Makefile) | `Makefile/CM7/build/STM32H757XIH6_CM7` | `0x08000000` |
| [CM4](Makefile/CM4/Makefile) | `Makefile/CM4/build/STM32H757XIH6_CM4` | `0x08100000` |

启用双核启动。手动烧录时保留另一核镜像。`.hex` 自带地址，`.bin` 按上表指定地址。

1. 用 VS Code 打开 `03_Firmware/02_Application`，连接 J-Link（SWD）。换机时核对[构建](.vscode/tasks.json)和[调试](.vscode/launch.json)工具路径。
2. 按 F5 启动 Cortex-Debug。`Build All` 先构建 CM4，再构建 CM7。失败时[停止调试](.vscode/settings.json)，避免烧录旧镜像。
3. 依次加载 CM4、CM7 的 `.elf` 后，程序停在 CM7 的 `main`。再按 F5 继续运行。

GNU Make 4.4.1 和 Arm GCC 15.2.1 全量构建通过。两核向量表地址与上表一致，GDB 离线断点均定位到各自的 `main.c`。

## 观察串口输出

PA9（TX）接 3.3 V USB 转串口模块的 RX 并共地，PA10 可不接。终端设为 115200、8N1、无流控。每秒约一行 `[CM7]`、两行 `[CM4]`，顺序不限。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
