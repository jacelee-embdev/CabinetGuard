# 04 · STM32H757XIH6 重构双核 Debug 日志模块

上一版只有 `Debug_Printf()` 会获取 HSEM1。普通 `printf()` 可以绕过锁，后续接入 EasyLogger 还需要发送已经格式化好的字节串。于是把加锁位置移到两者都能调用的 `Debug_Write()`。

## 这一版的调用关系

```text
printf() → Newlib → _write() → Debug_Write()
                                    ↓
                              Debug_Lock()
                                    ↓
                              Debug_UartWrite()
                                    ↓
                              Debug_Unlock()
```

## 重构步骤

1. **拆分接口。** 在 `Common/Debug/debug.h` 中公开初始化和按长度写入两个接口，移除 `Debug_Printf()`。上层可以直接用标准 `printf()`，也能将一块已格式化的数据一次性交给 Debug。

```c
int Debug_Init(void);
int Debug_Write(const void * const p_data, const size_t size);
```

2. **集中初始化。** 两核在各自的 `main.c` 调用 `Debug_Init()`。它检查 HSEM 时钟，为每核的 `stdout` 设置 128 字节行缓冲。CM4 的 USART1 时钟请求也移入这里。CM7 仍负责配置串口，完成 `Debug_Init()` 后才释放启动时持有的 HSEM1。
3. **接管 Newlib 输出。** 在 `Common/Debug/debug.c` 中实现强定义的 `_write()`，覆盖两核 `syscalls.c` 中的弱定义。新的 `_write()` 将缓冲区和长度直接交给 `Debug_Write()`，省去逐字节调用 `__io_putchar()` 的环节。
4. **把锁移到写入层。** `Debug_Write()` 校验参数，调用 `Debug_Lock()` 获取 HSEM1，再由 `Debug_UartWrite()` 轮询标志并写入 `USART1->TDR`。无论发送成功或失败，取得的锁都由 `Debug_Unlock()` 释放。
5. **保留编译开关。** `DEBUG_LOG_ENABLE` 控制日志开关，`DEBUG_OUTPUT_MODE` 选择输出方式。本阶段使用 `DEBUG_OUTPUT_UART`，`DEBUG_OUTPUT_RTT` 仅预留。两个主循环都改回标准 `printf()`。

## 验证与使用边界

重新编译并烧录两核。串口终端应继续显示 CM7 和 CM4 的完整日志，调用处无需手动操作 HSEM。将 `DEBUG_LOG_ENABLE` 设为 `0U` 后重新构建，终端应停止输出。

**一次加锁保护一次 `Debug_Write()`。** Newlib 可能把一次较长的 `printf()` 拆成多次写入。若一条记录必须连续发送，先完整格式化，再调用一次 `Debug_Write()`。在主循环中使用，保持中断和 HAL 时基正常。
