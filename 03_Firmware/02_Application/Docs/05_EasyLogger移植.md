# 05 · STM32H757XIH6 双核移植 EasyLogger

上一版已经用 `Debug_Write()` 统一串口输出。本阶段增加日志等级、模块标签、时间和源码位置。EasyLogger 负责生成一条记录，Debug 继续负责双核互斥和发送。

## 最终方案

两核共用一份 EasyLogger 源码，分别编译、分别初始化。每核有自己的格式化缓冲区，只有实际写 USART1 时才需要竞争 HSEM1。

```text
log_i() / log_d() → EasyLogger → elog_port_output() → Debug_Write()
printf()          → _write()                        → Debug_Write()
```

## 移植步骤

1. **引入官方源码。** 从 [EasyLogger 官方仓库](https://github.com/armink/EasyLogger) 取出 `inc/`、`src/`、`port/` 和 `plugins/`，放到工程根目录的 `Middlewares_User/EasyLogger/`。保留四个目录的完整内容，示例和文档不随工程引入。
2. **配置同步输出。** 在 `inc/elog_cfg.h` 中开启日志、颜色和源码位置，保留同步输出。两核的 Makefile 加入 `inc/`、`init/` 头文件路径，编译 `src/elog.c`、`src/elog_utils.c`、`port/elog_port.c` 和 `init/elog_init.c`。插件保留在目录中，当前不参与构建。
3. **接入 Debug。** 在 `port/elog_port.c` 的 `elog_port_output()` 中按长度转交整条日志。两个模块真正连接在这一行。

```c
const int written = Debug_Write(p_log, size);
```

4. **适配时间和锁。** `elog_port_get_time()` 用本核的 `HAL_GetTick()` 生成秒和毫秒。当前每核只有主循环打印，`elog_port_output_lock()` 和 `elog_port_output_unlock()` 留空，不在日志端口关闭全局中断。跨核互斥由已有的 HSEM1 完成。
5. **新增初始化模块。** 在 `init/elog_init.c` 和 `init/elog_init.h` 中封装 `Elog_Init()`。先调用库函数 `elog_init()`，再用 `elog_set_fmt()` 为各等级配置时间、级别、标签、路径、行号和函数名，最后调用 `elog_start()`。
6. **在两核入口启用日志。** 两核先执行 `Debug_Init()`，再在日志开启时执行 `Elog_Init()`。CM7 要先释放启动时持有的 HSEM1，因为 `elog_start()` 本身就会输出初始化日志。

## 各模块如何使用

在包含 `elog.h` 前定义本文件的 `LOG_TAG`。只有负责初始化的文件还需要包含 `elog_init.h`。

```c
#define LOG_TAG "CM7"
#include "elog.h"
#include "elog_init.h"
```

`log_i("System Running...")` 会自动使用当前文件的标签，等价于 `elog_i(LOG_TAG, "System Running...")`。CM4 的 `main.c` 将 `LOG_TAG` 定义为 `"CM4"`，其他模块可各自定义标签。

## 验证

| 入口文件 | 主循环调用 | 串口预期 |
|---|---|---|
| `CM7/Core/Src/main.c` | `log_i("System Running...")` | 每秒约一条 `I/CM7` |
| `CM4/Core/Src/main.c` | `log_d("System Running...")` | 每秒约两条 `D/CM4` |

两核都调用了 `elog_start()`，因此启动时可能看到两条 EasyLogger 初始化消息。检查两种标签能否持续出现，并核对行号是否对应各自的调用位置。
