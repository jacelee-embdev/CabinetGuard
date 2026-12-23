# 02 · STM32H757XIH6 将 CM7 的 printf 重定向到 USART1

基础工程已经初始化 USART1。本阶段只在 CM7 增加标准输出重定向，让主循环每秒打印一次运行状态。CM4 仍只参与启动同步。

## 相比基础工程的改动

1. **调整时钟。** 在 CubeMX 中改用内部 64 MHz HSI 驱动 PLL1，设置 M = 4、N = 60、P = 2。CM7 主频为 480 MHz，AHB 二分频后 CM4 为 240 MHz，APB2 为 120 MHz。USART1 仍使用 115200 波特率。
2. **包含标准头文件。** 在 `CM7/Core/Src/usart.c` 的 `USER CODE BEGIN 0` 和 `CM7/Core/Src/main.c` 的 `USER CODE BEGIN Includes` 区域各加入 `#include <stdio.h>`。
3. **实现单字符发送。** 在 `usart.c` 的 `USER CODE BEGIN 1` 区域加入以下重定向函数。当前使用 GCC，实际编译的是 `__io_putchar()` 分支。

```c
#ifdef __GNUC__
    #define PUTCHAR_PROTOTYPE int __io_putchar(int ch)
#else
    #define PUTCHAR_PROTOTYPE int fputc(int ch, FILE *f)
#endif

PUTCHAR_PROTOTYPE
{
    uint8_t data = (uint8_t)ch;

    HAL_UART_Transmit(&huart1, &data, 1, HAL_MAX_DELAY);

    return ch;
}
```

4. **在 CM7 主循环测试。** 在 `main.c` 的 `USER CODE BEGIN 3` 区域加入以下两行。

```c
printf("[CM7] System Running...\r\n");
HAL_Delay(1000);
```

## printf 如何到达串口

```text
printf() → _write() → __io_putchar() → HAL_UART_Transmit() → USART1
```

CubeMX 已在 `CM7/Core/Src/syscalls.c` 中提供弱定义的 `_write()`。它遍历缓冲区，每次调用 `__io_putchar()` 发送一个字节。因此这一步只需补上字符发送函数，保留生成的 `syscalls.c`。

## 验证

在工程根目录执行 `make -C Makefile`，将 CM7 和 CM4 固件分别烧录到 `0x08000000` 和 `0x08100000`。若使用带地址的 HEX 文件，直接按文件中的地址烧录。

将 PA9 接到 3.3 V USB 转串口模块的 RX，两端共地。终端选择 115200、8N1、无流控。复位后应每秒看到一行 `[CM7] System Running...`。
