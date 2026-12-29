[简体中文](README_zh.md) | **English**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](../../LICENSE)

# STM32H757XIH6 Application · Dual-Core A/B Updates and Boot Confirmation

The CM7 and CM4 cores in [CabinetGuard](../../README.md) each run FreeRTOS. CM7 manages startup for both cores and handles Ethernet communication. CM4 uses shared RAM to acknowledge startup and report its heartbeat.

## Key Changes and Implementation Steps

The CM7 application builds on v0.8.6 by adding a W5500 driver and a TCP client. The board initiates a connection to the PC and echoes the data it receives. Over-the-air (OTA) firmware updates are not yet implemented.

### Project Structure

| Directory | Responsibilities |
| --- | --- |
| `Common/` | Flash and EEPROM layouts, inter-core communication, CRC, logging, and tracing |
| `CM7/01_APP/` | Task creation, CM4 startup, firmware confirmation, watchdog servicing, networking, and RTT diagnostics |
| `CM7/02_System/` | Network settings |
| `CM7/03_Middlewares_User/` | WIZnet ioLibrary |
| `CM7/04_BSP/` | EEPROM, Flash, MPU, watchdog, and W5500 drivers |
| `CM4/01_APP/` | Heartbeat task creation and shared counter updates |
| `Core/` on each core, `Drivers/`, `Middlewares/` | Startup, peripherals, HAL, and FreeRTOS |
| `Makefile/`, `.vscode/` | Linker scripts, builds, and debugging for both cores and their A/B slots |

### New Files and Public APIs

The network task has exclusive access to the W5500 and socket 0. The only role of `test_task.c` is to forward RTT requests.

**Network task and configuration**

| Files | Public API and purpose |
| --- | --- |
| [network_task.c/.h](CM7/01_APP/06_Network_Task/network_task.h) | `OS_Init()` creates the task. Its entry point, `Network_TaskEntry()`, initializes the chip, waits for the link, connects to the server, exchanges data, and handles retries. `network_state_t` defines the task states. |
| Test interfaces in `network_task.h` | `Network_InitQueue()` creates the queue and returns 1 on success. `Network_Post(command)` submits a `network_command_t` without blocking. It returns 1 if the request was queued or 0 on failure. |
| `network_config.h` | Defines configuration macros only. `NETWORK_IP`, `NETWORK_MAC`, `NETWORK_MASK`, and `NETWORK_GATEWAY` configure the board. `NETWORK_HOST` and `NETWORK_TCP_PORT` identify the server. `NETWORK_RETRY_MS` defaults to 3000 ms. |

**[bsp_w5500.c/.h](CM7/04_BSP/W5500/bsp_w5500.h) · Chip and link management**

| API | Purpose |
| --- | --- |
| `W5500_Init(&version)` | Resets the chip, registers SPI callbacks, checks the chip ID, and allocates socket buffers. The reset drops existing connections. |
| `W5500_ReadVersion(&version)` | Checks whether `VERSIONR` reads `0x04` without resetting the chip. |
| `W5500_ConfigureNetwork()` | Applies and verifies static network settings and enables ping replies. Configuration can succeed with the cable unplugged. |
| `W5500_ReadNetwork(&info)` | Fills a `w5500_network_t` structure with the MAC address, IP address, subnet mask, gateway, and link state. |
| `W5500_ReadLink(&up)` | Reads the PHY link state. On success, `up=1` means the link is up and `0` means it is down. |
| `W5500_BeginIO()`, `W5500_IOStatus()` | Internal BSP helpers. The first checks the calling context and clears the previous result. The second reports the first SPI error in the current operation. |

**[bsp_w5500_tcp.c/.h](CM7/04_BSP/W5500/bsp_w5500_tcp.h) · Nonblocking TCP client**

| API | Purpose |
| --- | --- |
| `W5500TCP_Connect()` | Starts a connection to the configured server. |
| `W5500TCP_Poll()` | Checks the link, handshake, send completion, and timeouts. Continue polling even when the connection is idle. |
| `W5500TCP_Send(data, length)` | Returns the number of bytes accepted for transmission. Retry any unsent bytes. A successful call does not guarantee delivery to the peer. |
| `W5500TCP_Receive(data, capacity)` | Returns the number of bytes read into the buffer. |
| `W5500TCP_Close()` | Closes the socket and discards pending data. The network task decides when to reconnect. |

Send and receive calls return a positive byte count or 0 if no bytes were transferred. The other BSP calls return a `w5500_status_t` value. A return value of 0 means success. For connect and poll, 1 means the handshake is still in progress. Negative values indicate an error or a connection closed by the peer.

**WIZnet and STM32 drivers**

| New files | Purpose |
| --- | --- |
| [wizchip_conf.c/.h](CM7/03_Middlewares_User/WIZnet/wizchip_conf.h) | `reg_wizchip_*_cbfunc()` functions register callbacks. `wizchip_init()` allocates buffers. `ctlwizchip()` and `ctlnetwork()` provide access to chip and network settings. |
| [w5500.c/.h](CM7/03_Middlewares_User/WIZnet/w5500.h) | `getVERSIONR()`, `getSn_SR()`, and `getSn_IR()` read the chip ID, socket state, and interrupt flags, respectively. |
| [socket.c/.h](CM7/03_Middlewares_User/WIZnet/socket.h) | `socket()`, `connect()`, `send()`, `recv()`, and `close()` manage hardware sockets and transfer data. |
| [spi.c/.h](CM7/Core/Inc/spi.h) | CubeMX generates `MX_SPI1_Init()` and the `hspi1` handle. The project includes ST's `stm32h7xx_hal_spi.c/.h`, `stm32h7xx_hal_spi_ex.c/.h`, and `stm32h7xx_ll_spi.h`. |

## Build and Verification

From the Application directory, run [Build All](.vscode/tasks.json) to build all four images. To build only CM7 slot B, run the following command.

```bash
make -C Makefile/CM7 APP_SLOT=B
```

| Core | `build_A/` | `build_B/` |
| --- | --- | --- |
| CM7 | `0x08020000` | `0x080A0000` |
| CM4 | `0x08120000` | `0x081A0000` |

Flash each BIN file at the address listed in the [partition table](../01_Bootloader/README.md). The current F5 configuration still points to an older ELF file. Both cores still report `v0.8.6` at startup.

Both CM7 slots built successfully. Hardware tests confirmed ping replies, TCP echo, and automatic reconnection after a cable disconnect and reconnect or a server restart. After the RTT command set was simplified, the firmware was rebuilt and tested in simulation.

A timeout occurred while CM7 was waiting for the CM4 startup acknowledgment. The cause is still unknown.

## License

This project is licensed under the **MIT License**. Copyright (c) 2026 JesMicro. See the [LICENSE](../../LICENSE) file in the project root for the full license text. Third-party components are subject to their respective licenses.
