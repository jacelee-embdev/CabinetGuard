# 06 · STM32H757XIH6 双核移植 SEGGER RTT

上一版已接入 EasyLogger，两核通过 HSEM1 互斥写 USART1。本阶段在 `Debug_Write()` 中增加 RTT 输出。CM7 和 CM4 的日志调用保持不变，J-Link 通过 SWD 从共享 SRAM 读取日志，无需额外连接串口线。

## 最终方案

```text
       printf()                     log_i() / log_d()
          ↓                                 ↓
       _write()                     elog_port_output()
          └────────────────┬────────────────┘
                           ↓
                      Debug_Write()
                           ↓
                      Debug_Lock()
          ┌────────────────┴────────────────┐
          ↓                                 ↓
   Debug_RttWrite()                  Debug_UartWrite()
          ↓                                 ↓
SEGGER_RTT_Write(0, …)                   USART1
          └────────────────┬────────────────┘
                           ↓
                     Debug_Unlock()
```

**HSEM1 决定谁可以写，共享控制块记录下一次从哪里写。** 两核各自编译 RTT 代码，但访问同一份读写索引和缓冲区。CM7 写完更新写索引，CM4 取得锁后从更新后的位置继续写。

## 移植步骤

1. **引入 RTT。** 将源码放入 `Middlewares_User/SEGGER_RTT/`，两核的 Makefile 加入该头文件路径，只编译 `SEGGER_RTT.c`。沿用现有格式化逻辑，不编译 `SEGGER_RTT_printf.c` 和汇编文件。保留官方的汇编选择宏和内存屏障。
2. **配置通道 0。** 在 `SEGGER_RTT_Conf.h` 中将上行缓冲区从 1024 字节扩大到 4096 字节，下行保留 16 字节。上行用于向电脑发送日志，空间不足时跳过本次写入，避免等待上位机。
3. **统一内存布局。** 将控制块放入 `.rtt_cb`，缓冲区放入 `.rtt_buffer`，均按 32 字节对齐。两核各自的 `stm32h757xx_flash_CM7.ld` 和 `stm32h757xx_flash_CM4.ld` 从 SRAM4 的 `0x38000000` 起预留 8 KiB，将这两个段依次放入 `.rtt_shared (NOLOAD)`，避开启动清零范围。
4. **配置 CM7 的 MPU。** 新增 `CM7/BSP/MPU/bsp_mpu.c` 和 `bsp_mpu.h`，更新 CM7 Makefile。CM7 在原有 `MPU_Config()` 后调用 `MPU_ConfigRttRegion()`，用区域 1 将这 8 KiB 设为可共享、不可缓存。保留区域 0，本阶段未开启 D-Cache。
5. **只初始化一次。** CM7 仍先取得 HSEM1，再用 HSEM0 唤醒 CM4。在 RTT 模式下，只有 CM7 在 `Debug_Init()` 内调用 `SEGGER_RTT_Init()`，完成后释放 HSEM1。CM4 首次写入要等到这把锁可用。
6. **增加输出分支。** 在 `Common/Debug/debug.c` 新增 `Debug_RttWrite()`，调用 `SEGGER_RTT_Write(0U, p_data, (unsigned)size)` 整块发送。在 `Common/Debug/debug.h` 中将 `DEBUG_OUTPUT_MODE` 默认设为 `DEBUG_OUTPUT_RTT`，设为 `DEBUG_OUTPUT_UART` 可切回 USART1。保留 CubeMX 生成的串口初始化。

## 编译与实板验证

两核使用相同的日志配置。RTT、USART1 和关闭日志（`DEBUG_LOG_ENABLE = 0U`）三种配置均已编译通过。对比两份 Map 和 ELF 文件，RTT 共享段实际占用 4320 字节。

| 对象 | 两核一致的地址 | 大小 |
|---|---|---|
| `_SEGGER_RTT` 控制块 | `0x38000000` | 168 字节 |
| `_acDownBuffer` 下行缓冲区 | `0x380000C0` | 16 字节 |
| `_acUpBuffer` 上行缓冲区 | `0x380000E0` | 4096 字节 |

1. 在 VS Code 按 F5 构建、烧录两核。停在 CM7 的 `main()` 后再次按 F5 继续运行。
2. 调试期间在 RTT Viewer 选择 `Existing Session`。独立连接时先结束调试，再选择 `STM32H757XI_M7`、SWD、4000 kHz。手动指定控制块地址 `0x38000000`，查看通道 0。
3. 实测同一窗口能看到 `I/CM7` 和 `D/CM4`，分别约每秒一条和两条。RTT 模式下 USART1 不输出这些日志。

## 彩色日志实测

RTT Viewer V8.12g 提示不支持 ANSI 参数 `22`。保留 EasyLogger 原始配色，退出 Viewer 和调试会话，用 J-Link Commander 在电脑上开启 TCP 服务。实测默认端口 `19021` 被占用，改用 `19121`。

在第一个 PowerShell 窗口启动 J-Link，按本机安装位置调整路径。

```powershell
& "D:\SEGGER\JLink_V812g\JLink.exe" -device STM32H757XI_M7 -if SWD -speed 4000 -autoconnect 1 -RTTTelnetPort 19121
```

在 `J-Link>` 输入 `exec SetRTTAddr 0x38000000`，保持窗口开启。在 Windows Terminal 的第二个 PowerShell 窗口执行以下命令，实测 INFO 显示青色，DEBUG 显示绿色。

```powershell
$client = [Net.Sockets.TcpClient]::new("127.0.0.1", 19121)
try {
    $reader = [IO.StreamReader]::new($client.GetStream())
    while ($null -ne ($line = $reader.ReadLine())) {
        [Console]::WriteLine($line)
    }
} finally {
    $client.Dispose()
}
```
