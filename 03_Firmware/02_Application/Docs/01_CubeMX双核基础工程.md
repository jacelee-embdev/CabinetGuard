# 01 · STM32H757XIH6 的 CubeMX 双核基础工程

本阶段用 STM32CubeMX 生成 CM7 和 CM4 两套启动代码。CM7 负责配置系统时钟、GPIO 和 USART1，两核完成初始化后都进入空循环。

## CubeMX 配置步骤

1. **选择芯片。** 新建工程，选择 `STM32H757XIH6`，保留 Cortex-M7 和 Cortex-M4 两个内核。两核的 HAL 时基均选择 SysTick。
2. **保留 SWD 调试接口。** 在 DEBUG 中选择 Serial Wire，使用 PA13（SWDIO）和 PA14（SWCLK）。
3. **配置外部时钟。** 在 RCC 中将 HSE 设为 Bypass，由 PH0 输入 25 MHz 外部时钟。复用时应按板上的时钟源选择模式。`.ioc` 还将 PC14、PC15 分配给 LSE 晶振，本阶段的系统时钟只使用 HSE。
4. **配置时钟树。** 在 Clock Configuration 中直接选择 HSE 作为 SYSCLK，不启用 PLL。SYSCLK、AHB 和各 APB 总线均不分频，频率为 25 MHz。
5. **配置 USART1。** 将 USART1 分配给 CM7，选择 Asynchronous。PA9 为 TX，PA10 为 RX。波特率 115200，8 位数据、无校验、1 位停止位、无硬件流控。
6. **生成 Makefile 工程。** 在 Project Manager 中选择 Makefile，勾选按外设生成独立的 `.c/.h` 文件和重新生成时保留用户代码。保存 `STM32H757XIH6.ioc`，生成代码。

## 生成后检查

| 文件 | 检查内容 |
|---|---|
| `CM7/Core/Src/main.c` | `SystemClock_Config()` 使用 HSE，唤醒 CM4 后调用 `MX_GPIO_Init()` 和 `MX_USART1_UART_Init()` |
| `CM4/Core/Src/main.c` | 开启 HSEM0 通知，进入 D2 域 STOP 模式，唤醒后执行 `HAL_Init()` |
| `CM7/Core/Src/usart.c` | 定义句柄 `huart1`，配置 USART1 及引脚 |

CubeMX 已生成双核启动握手。CM4 先等待，CM7 配好时钟后获取并释放 HSEM0，唤醒 CM4。此时 HSEM0 只负责启动同步。

## 验证

将 GNU Make 和 Arm GNU Toolchain 加入 `PATH`，在工程根目录运行 `make -C Makefile`。确认 `Makefile/CM4/build/` 和 `Makefile/CM7/build/` 分别生成固件。

烧录两核后，可分别在各自的主循环设置断点。此时 USART1 已初始化，程序还没有调用 `printf()`，串口没有日志是正常现象。
