**简体中文** | [English](README.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 CM7 与 CM4 共用 USART1 日志模板

## 工程用途

[机柜卫士](../../README_zh.md)的双核应用固件，可在同一串口终端查看 CM7（480 MHz）和 CM4（240 MHz）的日志。

[CubeMX 工程](STM32H757XIH6.ioc)使用 STM32CubeMX 6.16.1 和 STM32CubeH7 V1.12.1。双核架构见 [ST AN5557](https://www.st.com/resource/en/application_note/dm00733995-stm32h745755-and-stm32h747757-lines-dualcore-architecture-stmicroelectronics.pdf)。

## 本次关键变更与实现步骤

在 `004-dual-core-usart1-hsem-mutex` 的基础上移植 EasyLogger，与标准 `printf()` 共用 Debug 模块。

1. **复用 Debug 日志框架**。上层负责格式化，底层通过 [`Debug_Write()`](Common/Debug/debug.c) 统一发送。当前使用 [USART1](CM7/Core/Src/usart.c)，RTT 仅预留配置。

   ```text
   printf()   → _write()           ─┐
                                    ├→ Debug_Write() → USART1
   EasyLogger → elog_port_output() ─┘
   ```

2. **引入 EasyLogger 源码**。将源码放入 `Middlewares_User/EasyLogger/`，在两核的 Makefile 中添加源文件和头文件路径。
3. **配置 EasyLogger**。在 [elog_cfg.h](Middlewares_User/EasyLogger/inc/elog_cfg.h) 中启用日志、ANSI 颜色和源码位置。采用同步输出，未启用异步和缓冲输出。
4. **适配日志输出接口**。在 [elog_port.c](Middlewares_User/EasyLogger/port/elog_port.c) 的 `elog_port_output()` 中，将整条日志一次交给 Debug 模块，由 HSEM1 防止两核交错发送。

   ```c
   const int written = Debug_Write(p_log, size);
   ```

   `elog_port_get_time()` 通过本核的 `HAL_GetTick()` 获取运行时间，精确到毫秒。

5. **封装日志初始化函数**。新增 [elog_init.c](Middlewares_User/EasyLogger/init/elog_init.c) 和 [elog_init.h](Middlewares_User/EasyLogger/init/elog_init.h)，在 `Elog_Init()` 中为各级日志统一配置时间、级别、标签、文件路径、行号和函数名。
6. **在双核中启用 EasyLogger**。两核先调用 `Debug_Init()`，再调用 `Elog_Init()`。后者会打印启动日志，因此 CM7 需在两次调用之间释放 HSEM1。在包含 `elog.h` 前用 `LOG_TAG` 指定核名，主循环按不同级别打印日志。

   **[CM7](CM7/Core/Src/main.c)**

   ```c
   log_i("System Running...");
   HAL_Delay(1000U);
   ```

   **[CM4](CM4/Core/Src/main.c)**

   ```c
   log_d("System Running...");
   HAL_Delay(500U);
   ```

## 使用限制

在中断开启、HAL 时基正常的主循环中打印。获取 HSEM1 最多等 100 ms，每次等待串口标志最多等 5 ms。超时不重试，可能丢行或截断。

关闭日志时，将 [debug.h](Common/Debug/debug.h) 中的 `DEBUG_LOG_ENABLE` 设为 `0U`，重新构建并烧录两核。

## 构建和烧录

将 GNU Make 和 Arm GNU Toolchain 加入 `PATH`，在本目录运行[总 Makefile](Makefile/Makefile)。

```sh
make -C Makefile
```

| 核心 | 输出文件名（不含扩展名） | Flash 起始地址 |
|---|---|---|
| [CM7](Makefile/CM7/Makefile) | `Makefile/CM7/build/STM32H757XIH6_CM7` | `0x08000000` |
| [CM4](Makefile/CM4/Makefile) | `Makefile/CM4/build/STM32H757XIH6_CM4` | `0x08100000` |

启用双核启动。手动烧录时保留另一核镜像。`.hex` 自带地址，`.bin` 按表指定地址。

1. 用 VS Code 打开 `03_Firmware/02_Application`，连接 J-Link（SWD）。换机时核对[构建](.vscode/tasks.json)和[调试](.vscode/launch.json)工具路径。
2. 按 F5 启动 Cortex-Debug。`Build All` 依次构建 CM4、CM7，失败时[停止调试](.vscode/settings.json)。
3. 依次加载两份 `.elf` 后停在 CM7 的 `main`。再按 F5 继续运行。

两核全量构建通过，向量表地址与上表一致。GDB 离线检查有编码警告，两个断点均定位到各自的 `main.c`。

## 观察串口输出

PA9（TX）接 3.3 V USB 转串口模块的 RX 并共地。终端设为 115200、8N1、无流控。启动时每核输出一条 `I/elog`，随后每秒约一行 `I/CM7`、两行 `D/CM4`，顺序不限。

## 许可证

本项目采用 **MIT License** 开源许可证。Copyright (c) 2026 JesMicro。完整条款请参阅根目录的 [LICENSE](../../LICENSE) 文件。第三方组件遵循各自的许可证。
