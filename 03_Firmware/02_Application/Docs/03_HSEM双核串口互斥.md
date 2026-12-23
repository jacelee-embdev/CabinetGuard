# 03 · STM32H757XIH6 用 HSEM 保护双核串口日志

上一阶段只有 CM7 使用 USART1。本阶段让 CM4 也能打印日志。既要让 CM4 等到串口初始化完成，又要防止两核同时写入串口，造成字符交错。

## 两个硬件信号量如何分工

| 信号量 | 用途 | 持有时间 |
|---|---|---|
| HSEM0 | 沿用 CubeMX 的启动通知 | CM7 获取后立即释放，唤醒 CM4 |
| HSEM1 | 保护 USART1 初始化 | CM7 唤醒 CM4 前取得，串口就绪后释放 |
| HSEM1 | 保护运行时的日志输出 | 从 `Debug_Printf()` 格式化前到最后一个字符发送完成 |

## 实现步骤

1. **新增公共模块。** 在 `Common/Debug/` 下创建 `debug.c`、`debug.h`，两核的 Makefile 都加入该源文件和头文件路径。将 `DEBUG_HSEM_ID` 设为 `1U`。
2. **保护启动过程。** 在 `CM7/Core/Src/main.c` 中，先调用 `HAL_HSEM_FastTake(DEBUG_HSEM_ID)` 取得 HSEM1，再通过 HSEM0 唤醒 CM4。CM7 完成 `MX_USART1_UART_Init()` 后释放 HSEM1。
3. **让 CM4 访问 USART1。** 在 `CM4/Core/Src/main.c` 中，唤醒并完成 HAL 初始化后调用 `__HAL_RCC_C2_USART1_CLK_ENABLE()`。GPIO 和串口参数仍由 CM7 配置。
4. **共用字符发送函数。** 将 `__io_putchar()` 的实现从 CM7 的 `usart.c` 移到公共 `debug.c`。CM4 没有 CM7 工程中的 `huart1`，因此两核都先等发送寄存器可写，再直接写 `USART1->TDR`。
5. **用一次调用输出一条记录。** 两核主循环改用 `Debug_Printf()`。它先获取 HSEM1，再格式化、发送和刷新输出，最后等待 USART1 的发送完成标志 `TC`，释放 HSEM1。

```text
Debug_Printf()
  ├─ 获取 HSEM1
  ├─ vprintf() → _write() → __io_putchar() → USART1->TDR
  ├─ fflush(stdout) → 等待 TC
  └─ 释放 HSEM1
```

**这一版的锁放在 `Debug_Printf()` 里。** 逐字节发送期间一直持锁。直接调用 `printf()` 会绕过这层保护。

## 验证

在串口终端选择 115200、8N1。CM7 每次打印后延时 1000 ms，CM4 延时 500 ms。两种前缀出现的顺序可以变化，检查同一行中是否混入另一核的字符。

```text
[CM7] System Running...
[CM4] System Running...
[CM4] System Running...
```

在 HAL 时基正常、中断开启的主循环中使用。获取 HSEM1 最多等待 100 ms，单次等待串口标志的超时为 5 ms。超时返回 `-1`，发送中途超时可能留下半行。
