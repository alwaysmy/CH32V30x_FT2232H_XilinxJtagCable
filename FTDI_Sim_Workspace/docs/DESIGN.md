# CH32V30x FT2232H / FT232H USB-JTAG & UART 仿真器设计文档

> **版本**: v1.5 (2026-12-19)  
> **目标平台**: WCH CH32V305 / CH32V307 (RISC-V32IMACF, 144 MHz, 内置 USBHS 480 Mbps PHY + 32 KB SRAM)  
> **参考硬件**: `PMODMaster_CH32V30x_20260405` (CH32V307RCT6, 外部 8 MHz 晶振, UID 派生唯一序列号 `1549C1A`/`1549C1B`)

---

## 1. 系统总体架构

固件基于 CherryUSB 设备栈构建，采用 **Bootloader + App 双区架构**，通过单颗 CH32V305/307 实现免外部 FTDI 芯片的高速 USB-JTAG（Channel A, MPSSE）+ 高速 USB-UART（Channel B, VCP）双通道仿真，直接兼容官方 Windows/Linux FTDI D2XX / VCP 驱动、Vivado Hardware Manager (`hw_server`)、Vitis/XSDB、OpenOCD 及 Efinity。

### 1.1 Flash 与 SRAM 资源规划

| 分区 / 资源 | 地址 / 大小 | 说明 |
|---|---|---|
| Bootloader | `0x08000000` (20 KB) | WCH IAP / USB 升级引导，校验 `BKP_DR1 == 0x5AA5` 决定驻留或跳转 App |
| App 固件 | `0x08005000` (236 KB) | 主业务固件（当前 `.text` ≈ 19.2 KB，`.data` ≈ 5.3 KB，`.bss` ≈ 7.7 KB） |
| 模拟 EEPROM | Flash 末尾扇区 / RAM 镜像 | 存储 VID/PID、SN (`012345A`/`012345B`)、厂商/产品字符串及 FTDI CRC16 校验 |
| SRAM 总占用 | **13.0 KB / 32 KB** (40.6%) | 包含 CherryUSB 端点缓存、JTAG IN 双缓冲 (2×1024 B)、UART RX 环形 DMA (2048 B) 及 UART TX/IN 双缓冲 |

### 1.2 引脚分配与硬件设计参考 (`PMODMaster_CH32V30x_20260405`)

> **完整硬件设计参考（含 CH32V307/305 最小系统、USBHS 走线、PMODMaster/A7 双板型引脚对照、SPI2 双线 SWD `330~470 Ω` 串阻原理及 4 端点 MCU 裁剪边界）已内置于 `tools/XLinkStudio` GUI 的「硬件设计参考」标签页，直接打开 `XLinkStudio.exe` 即可查阅。**

| 通道 | 信号 | MCU 引脚 | 外设复用 / 模式 |
|---|---|---|---|
| Channel A (JTAG) | TMS | `PA4` | GPIO 推挽输出 (50 MHz) |
| Channel A (JTAG) | TCK | `PA5` | SPI1_SCK (`AF_PP`) / GPIO 动态切换 |
| Channel A (JTAG) | TDO | `PA6` | SPI1_MISO (`IN_FLOATING`) / GPIO 动态切换 |
| Channel A (JTAG) | TDI | `PA7` | SPI1_MOSI (`AF_PP`) / GPIO 动态切换 |
| Channel B (UART) | TXD | `PA2` | USART2_TX (`AF_PP`, DMA1_Ch7) |
| Channel B (UART) | RXD | `PA3` | USART2_RX (`IN_FLOATING`, DMA1_Ch6 Circular) |
| USB | D+/D- | `PB7`/`PB6` | USBHS 内置高速 PHY (480 Mbps / 12 Mbps 全速回退) |

---

## 2. USB 协议栈与双速 (HS / FS) 回退机制

### 2.1 双速描述符与动态 MPS 适配
- 同时注册 `usbd_desc_register` 的 **High-Speed (480 Mbps, Bulk MPS = 512 B)** 与 **Full-Speed (12 Mbps, Bulk MPS = 64 B)** 配置描述符，以及 `Device Qualifier` / `Other Speed Configuration` 描述符。
- 在 `USBD_EVENT_CONFIGURED` 回调中动态读取当前协商速度，设置运行时 `ftdi_ep_mps`（512 或 64）：
  - JTAG 与 UART 的 USB IN 封包逻辑按 `ftdi_ep_mps` 自动在每个包首部插入 2 字节 FTDI Modem/Line Status 头部（HS 每包 2+510 B，FS 每包 2+62 B）。
  - 实测插接 USB 1.1/2.0 Full-Speed 集线器或强制 FS 枚举时，JTAG 与 UART 均能正常回退工作。

### 2.2 FTDI Vendor Control 请求支持
完整实现 FTDI 驱动初始化及运行时所需的 Vendor Control 请求：
- `SIO_RESET (0x00)`: 复位通道状态机、清 FIFO（`value=1` 清 RX，`value=2` 清 TX）。
- `SIO_SET_MODEM_CTRL (0x01)` / `SIO_SET_FLOW_CTRL (0x02)` / `SIO_SET_BAUD_RATE (0x03)` / `SIO_SET_DATA (0x04)` / `SIO_GET_MODEM_STATUS (0x05)`。
- `SIO_SET_LATENCY_TIMER (0x09)` / `SIO_GET_LATENCY_TIMER (0x0A)`: 完整适配 1~255 ms（默认 16 ms；Vivado/D2XX 通常配置为 1~2 ms），通过 `soft_timer` 触发周期性短包/空状态包刷新。
- `SIO_SET_BITMODE (0x0B)`: 支持 `0x00` Reset、`0x02` MPSSE 模式切换。
- `SIO_READ_EEPROM (0x90)` / `SIO_WRITE_EEPROM (0x91)` / `SIO_ERASE_EEPROM (0x92)`: 完整响应 Digilent / Xilinx / FT_Prog 对内部 EEPROM 的读取校验（含正确 CRC16）。

---

## 3. Channel A：MPSSE 引擎与超长指令跨包零拷贝 SPI1 DMA 流式执行

### 3.1 超长 MPSSE 指令如何进入 SPI1 DMA？
FTDI MPSSE 的单条字节移位指令（如 `0x19` 写 TDI、`0x39` 读写 TDI/TDO）长度字段为 16 位（`LengthL | (LengthH << 8)`），单条指令最长可携带 **65,536 字节** 的有效载荷，而 USB 2.0 HS Bulk OUT 单包上限仅为 **512 字节**（FS 为 64 字节）。

固件采用 **状态持久化 + 跨包流式切片（Streaming Slicing）+ 零拷贝 SPI1 DMA** 架构，完全不需要 64 KB 的大缓冲区：

1. **状态跨包持久化**：全局静态状态 `m_state`（`MPSSE_TRANSMIT_BYTES`）、当前指令字节 `m_cmd` 和剩余字节计数 `m_len`（0-based，实际剩余 `rem = m_len + 1`）在多个 USB OUT 包之间持续保持。
2. **首包解析**：第一个 512 B OUT 包到达时，状态机依次消耗 `[cmd, len_l, len_h]`（3 字节），进入 `MPSSE_TRANSMIT_BYTES`，剩余 `avail = req_size - rp`（通常 509 字节）。
3. **零拷贝直通 DMA**：
   - 计算本次切片长度 `chunk = min(rem, avail)`（纯读命令无 OUT 载荷时上限为 `sizeof(spi_rx_buf) = 512`）。
   - 当满足 Mode 0 硬件加速条件（`spi1_hw_ready && chunk >= 4 && !loopback`）时，直接将 USB OUT 接收缓冲区指针 `&req[rp]` 作为 **DMA1_Ch3 (SPI1_TX)** 的源地址传入 `spi1_dma_burst()`，**无任何中间 `memcpy`**。
   - 若指令包含 `CF_RTDO`（读 TDO），同步启动 **DMA1_Ch2 (SPI1_RX)** 写入 512 B `spi_rx_buf`，随后通过 `jtag_write_bulk()` 切分插入每 512 B 包头的 2 字节状态字，推入双缓冲 IN 队列 (`jtag_resp_buf[2][1024]`)。
4. **续包无缝衔接**：当前 OUT 包消费完毕（`rp == req_size`）但 `m_len > 0` 时，`mpsse_execute()` 保持 `m_state = MPSSE_TRANSMIT_BYTES` 返回，重新触发下一次 USB OUT 接收；下一个 512 B 包到来后直接从 `rp = 0` 继续执行下一个 512 B DMA Burst，直至 `chunk >= rem` 归零并回到 `MPSSE_IDLE`。

### 3.2 时钟挡位与“向上靠挡”策略
CH32V307 在默认 144 MHz 主频下，APB2 = 144 MHz，SPI1 支持 `/2, /4, /8, /16, /32, /64, /128, /256` 分频。面对 FTDI `0x86` (`SET_CLK_DIV`) 设置的目标频率 `req_hz`，固件采用**合理向上靠挡**策略（在信号完整性允许范围内取最接近且不低于需求的高效硬件分频，低于 375 kHz 时无缝回退软件 Bit-Bang）：

| 主机请求频率 (`req_hz`) | SPI1 分频 (144 MHz APB2) | 实际 TCK 频率 | 模式 |
|---|---|---|---|
| `>= 24 MHz` (如 Vivado 30 MHz) | `PCLK / 4` | **36.0 MHz** | SPI1 DMA（已验证无误码上限） |
| `12 ~ 24 MHz` (如 Vivado 15 MHz) | `PCLK / 8` | **18.0 MHz** | SPI1 DMA |
| `6 ~ 12 MHz` | `PCLK / 16` | **9.0 MHz** | SPI1 DMA |
| `3 ~ 6 MHz` | `PCLK / 32` | **4.5 MHz** | SPI1 DMA |
| `1.5 ~ 3 MHz` | `PCLK / 64` | **2.25 MHz** | SPI1 DMA |
| `0.75 ~ 1.5 MHz` | `PCLK / 128` | **1.125 MHz** | SPI1 DMA |
| `0.375 ~ 0.75 MHz` | `PCLK / 256` | **562.5 kHz** | SPI1 DMA |
| `< 375 kHz` | — | 软件延时精确拟合 | GPIO Bit-Bang |

> **可选超频测试桩**：`system_ch32v30x.c` 内置了 `#ifdef OC_TEST_MHZ`（168 / 192 / 216 MHz，基于 PLL2）的条件编译开关，默认未定义（零影响），仅用于评估不同系统主频下的硬件极限。

### 3.3 实测吞吐瓶颈分析（为何 36 MHz SPI1 实测为 25.52 Mbps？）
以 HelloFPGA-7020 的 4,045,665 B (`top.bit`) 烧录为例：
- **纯 SPI1 线速时间**（36 MHz）：$4,045,665 \times 8 / 36\text{ MHz} = \mathbf{0.899\text{ s}}$（每 512 B 包耗时约 **113.8 µs**）。
- **Vivado 实测总耗时**：**1.268 s**（有效吞吐 **25.52 Mbps**，相当于每 512 B 包平均耗时 **~156 µs**，多出约 **42 µs/包** 的开销）。

**核心瓶颈定位**：
1. **单缓冲 USB OUT 引起的微帧 NAK 间隔（主瓶颈，占 ~75% 额外开销）**：
   早期 `jtag_req_buf[512]` 为**单缓冲**时，固件必须在 `mpsse_execute()` 完整执行完 `spi1_dma_burst()`（约 114 µs 同步等待）之后，才调用 `jtag_out_start(0)` 重新发起 EP1 OUT 接收。由于 USB 2.0 HS 微帧周期为 125 µs，SPI 执行期间主机发来的下一个 Bulk OUT 令牌均收到 NAK，重新发起接收后常需等待下一个微帧调度窗口，形成约 30~40 µs 的总线空窗。
2. **SPI DMA 轮询循环内的 `cdc_uart_poll(0)` 与主循环开销（次瓶颈）**：
   `spi1_dma_burst()` 等待 DMA 完成期间反复调用 `cdc_uart_poll(0)` 以防止高波特率串口溢流，叠加单包状态机入口分发开销，引入数微秒延迟。
3. **Vivado 上位机事务开销**：`program_hw_devices` 本身包含前导 IR/DR 配置、状态轮询与 `DONE` 校验。

**优化效果（v1.2.1 已落地）**：已将 `jtag_req_buf` 升级为 **2×512 B Ping-Pong 双缓冲**，在 `jtag_out_callback` 收到包后立即翻转并向另一块空闲缓冲提交下一次 OUT 接收请求，使下一包的 USB 传输与当前包的 SPI1 DMA 移位完全流水线重叠；36 MHz 下 4.05 MB `.bit` 烧录实测进一步提速至 **1,101 ms (~29.40 Mbps，较 Bit-Bang 提速 12.9×)**。

### 3.4 GPIO 状态回读 (`0x81` / `0x83`) 校验机制说明
部分上位机（如 Xilinx Vivado / Digilent Adept 驱动识别、Efinity `hiftdi` 初始化）在建立 MPSSE 连接后会发送 `0x80`/`0x82` 配置方向与电平，再通过 `0x81` (`GET_DATA_BITS_LOW`) / `0x83` (`GET_DATA_BITS_HIGH`) 回读引脚状态以检测目标板 `VREF`、线缆类型或复用引脚电平。
- 本固件实现了真实的 GPIO 方向/输出寄存维护（`gpio_low_val/dir`、`gpio_high_val/dir`），并在 SPI1 模式下通过 `spi1_detach_pins()` / `spi1_attach_pins()` 正确协调 `PA5/PA6/PA7` 引脚控制权，不再需要写死魔数回传值，同时在无物理连接的高位口上保持确定性的上拉/状态回显。

---

## 4. Channel B：6 Mbps 高速串口 (USART2 Circular DMA + 硬件错误上报)

### 4.1 架构选择：为何采用 Circular DMA 轮询而非串口 IDLE 空闲中断？
固件**没有**使用 USART `IDLE` 空闲中断，而是采用 **DMA1_Ch6 2048 B 环形缓冲 (Circular Mode) + 主循环/`spi1_dma_burst` 间隙高频轮询 `DMA1_Channel6->CNTR`**：
- **避免高速连续流下的 IDLE 饥饿**：在 6 Mbps 持续打流（字符间隔 0，无总线空闲帧）时，`IDLE` 中断永远不会触发，必须额外依赖 DMA `HT`/`TC` 半满/全满中断；而在碎片小包与连续大流混合场景下，双路径中断同步容易引入竞态与额外中断现场切换开销（6 Mbps 下每秒 60 万字节，频繁中断会直接拖慢 JTAG）。
- **零中断开销 + 自动合包**：主循环与 SPI DMA 等待间隙读取硬件 `CNTR` 指针差值，自动将连续到达的字节批量搬运到 `uart_usb_in_buf[2][512]` 双缓冲，按 510 B 满包或 `latency_timer` 到期自动提交 USB IN。
- **TX 路径**：USB OUT 采用 2×512 B Ping-Pong 双缓冲，直接启动 `DMA1_Ch7` 推送至 `USART2->DATAR`，实现全双工 99.3% 线速利用率。

### 4.2 串口硬件错误检测与 FTDI Line Status 上报
在 `cdc_uart_poll()` 中持续监测 `USART2->STATR` 硬件错误标志位（`ORE` 溢出、`NE` 噪声、`FE` 帧错误、`PE` 奇偶校验错误）：
- 检测到任意错误位后，执行 CH32/STM32 标准清除序列（先读 `STATR` 再读 `DATAR` 注意：因 DMA 正在自动读 `DATAR`，读取 `STATR` 后下次 DMA 搬运即清除标志，若 DMA 静止则记录并由下一次读取清除），并将错误掩码锁存到 `uart_line_err`：
  - `USART_FLAG_ORE` → FTDI Line Status `bit 1 (0x02)` (Overrun Error)
  - `USART_FLAG_PE` → FTDI Line Status `bit 2 (0x04)` (Parity Error)
  - `USART_FLAG_FE` → FTDI Line Status `bit 3 (0x08)` (Framing Error)
- 在 `uart_in_submit()` 构造 FTDI 2 字节状态头时，将 `uart_line_err` 按位或入 `buf[1]`（在基础状态 `0x60` THRE|TEMT 之上）并清零锁存器，上位机驱动（VCP / D2XX `FT_GetStatus`）可准确感知链路硬件错误。

### 4.3 波特率上限说明
CH32V307 默认主频 144 MHz 且 `SetSysClockTo144_HSE()` 将 APB1 (PCLK1) 配置为 `144 MHz`（不分频，见 `main.c`），USART2 在 16 倍过采样下 `BRR >= 16` 对应理论上限为 `144 MHz / 16 = 9.0 Mbps`；固件中针对 6 Mbps (`BRR = 24`) 精确分频无误差，**无法在 144 MHz 下达到 12 Mbps**，工程稳定上限钳位在 **6 Mbps**。

---

## 5. 扩展自定义 USB 接口 (MI_02) 可行性结论

针对“在保留官方 FTDI 驱动免驱绑定的前提下，额外增加一个自定义 USB Interface（如控制/升级/状态上报接口）”的架构调研结论如下：

| 仿真模式 | Windows 驱动绑定结论 | 原因与工程建议 |
|---|---|---|
| **FT2232H (`VID_0403&PID_6010`)** | **可行（原生支持）** | 官方 WHQL `ftdibus.inf` 按接口级匹配 `USB\VID_0403&PID_6010&MI_00` 与 `&MI_01`。Windows `usbccgp.sys` 会自动将 `MI_00`/`MI_01` 绑定给 FTDI D2XX/VCP（`FT_ListDevices` 正常），同时将 `MI_02` 独立枚举给其他类驱动。 |
| **FT232H (`VID_0403&PID_6014`)** | **不可行（会破坏官方驱动）** | 官方 `ftdibus.inf` 仅匹配设备级 `USB\VID_0403&PID_6014`，**没有 `&MI_00` 条目**。一旦 `bNumInterfaces >= 2`，Windows 会加载 `usbccgp.sys` 并生成 `&MI_00`/`&MI_01`，导致通道 0 无法自动绑定官方 FTDI 驱动（除非自签修改 INF）。 |

**FT2232H 模式下 `MI_02` 的三种接口选型对比**：
1. **HID (`bInterfaceClass = 0x03`) — 最推荐**：Windows 原生免驱，无需 IAD、无需改 `bcdUSB`，且完全不受 Windows `HKLM\...\usbflags\040360100700\osvc` 注册表缓存污染，适合参数配置、模式切换、触发 IAP Bootloader 及诊断遥测。
2. **WinUSB (MS OS 2.0 描述符)**：支持 Bulk 高吞吐，实测 `bcdUSB = 0x0210` + BOS/MS OS 2.0 仅定向 `MI_02` 时，**保留 `bcdDevice = 0x0700`** 即可在 Windows 10 原生免驱加载 WinUSB（无需改为 `0x0701`，避免影响 FTDI 驱动的芯片型号识别；仅当主机注册表被旧缓存污染时再清理 `usbflags` 或评估备选方案；注意 MS OS 2.0 Configuration Subset 索引为 0-based）。
3. **CDC-ACM**：需额外占用 2 个连续接口（`MI_02` + `MI_03`），必须添加 IAD 并将设备描述符 `bDeviceClass/SubClass/Protocol` 设为 `0xEF / 0x02 / 0x01`。

### 5.1 `ftdibus.sys` 端点号硬编码约束与 4 端点 MCU（如 GD32F350）架构结论（2026-12-20 实测）

- **官方驱动硬编码端点号**：经 Windows 10 + 官方 `ftdibus.sys` 实机对照验证（详见证据见 `docs/TEST_REPORT.md` §17），`ftdibus.sys` 在 `StartDevice` 阶段严格校验端点地址——**`MI_00` 必须为 `0x81 / 0x02`，`MI_01` 必须为 `0x83 / 0x04`**。将任意通道改为同号复用或非标号（如 `0x81/0x01`、`0x82/0x02`、`0x83/0x01`）均会直接触发 `CM_PROB_FAILED_START (Code 10)` / `STATUS_DEVICE_CONFIGURATION_ERROR (0xC0000182)`；而 `MI_02` WinUSB 不受端点号限制。
- **对 4 双向端点 MCU（如 GD32F350，仅有 `EP0~EP3`）的直接影响**：
  - **FTDI JTAG + WinUSB DAPLink 二合一（可行，已实机验证）**：采用 `FT2232H (PID=0x6010, bcdDevice=0x0700, bcdUSB=0x0210)`，`MI_00` (JTAG) 用真实 `0x81/0x02`，`MI_02` (WinUSB DAPLink) 用真实 `0x01/0x82`（全部落在 `EP0~EP3`），`MI_01` 仅在描述符里填 `0x83/0x04` 哑巴占位、固件不注册硬件 `EP4`（且建议在 EEPROM 中关闭 Channel B 的 VCP 标志避免生成不可用 COM 口）。
  - **FTDI JTAG + 串口（在 4 端点 MCU 上无法免驱共存）**：因 `MI_01` 缺硬件 `EP4 (0x04)` 无法跑真 FT2232H Ch B 串口；若改用 `FT232H + CDC-ACM` 会破坏官方 `ftdibus.inf` 免驱匹配；若在 `FT2232H` 后再挂 `MI_02/MI_03` CDC-ACM 则需 3 个额外端点，同样超出 `EP1~EP3` 容量。需要真 JTAG + 串口共存应选用 `>=5` 组端点的 MCU（如 CH32V305/V307）。

---

## 6. 多厂商 FPGA 适配与未来扩展

- **Efinity (Trion/Titanium) 静态审计结论**：基于对主机已安装 Efinity Python `hiftdi` 栈的静态分析，旧版 MPSSE 状态机的主要潜在隐患在于未严格处理跨包命令与 `0x81`/`0x83` 引脚回读及低频 Bit-Bang 时序；新版状态机已系统性修复跨包连续性与状态回显，后续拿到 Efinity 开发板即可直接做硬件回归。
- **多 FPGA 厂商支持**：通过 EEPROM 配置表切换 VID/PID/厂商字符串/序列号前缀即可复用同一套硬件与内核支持 Xilinx、Altera/Intel、Efinity 等平台。
- **Port A 复用 MPSSE-SPI**：MPSSE 协议层本身已支持 `0x11`/`0x31` 等 MSB-First SPI 移位指令（当前 SPI1 DMA 已支持 Mode 0 LSB/MSB 切换），后续若接 SPI Flash/外设，仅需补充 CS GPIO 映射与 Mode 1/2/3（CPOL/CPHA）动态切换即可开放。

---

## 7. 独立代码审查与边角问题闭环 (DeepSeek + Kimi 双审)

针对 `usbd_ftdi.c`、`ftdi_mpsse.c`、`cdc_uart.c` 与 `Bootloader/User/main.c` 完成双模型独立静态审计，主要问题均已在 v1.2.1 闭环：

| 级别 | 位置 | 问题描述 | 状态与修复方案 |
|---|---|---|---|
| **P0** | `usbd_ftdi.c:569-698` | `usbd_ftdi_vendor_handler()` 在 USB EP0 中断上下文直接调用状态复位/串口重配，存在与主循环 DMA/状态机并发竞态 | **已修复 (v1.2.1)**：新增 `ftdi_poll_pending_ctrl()`，所有状态变更请求延迟到主循环原子消化 |
| **P1** | `usbd_ftdi.c:437-449`, `ftdi_mpsse.c:462-534` | `jtag_req_buf[512]` 单缓冲 + `spi1_dma_burst()` 同步等待，导致每 512 B 包约 42 µs 额外微帧空窗 | **已修复 (v1.2.1)**：升级为 `2×512 B` Ping-Pong OUT 双缓冲，实测 36 MHz 烧录提速至 **1,101 ms (29.40 Mbps)** |
| **P1** | `cdc_uart.c:324-343`, `ftdi_mpsse.c:974` | 6 Mbps 串口在主机停读或超长 `0x8F` 阻塞时 2 KB 环形 DMA 存在静默覆盖风险 | **已修复 (v1.2.1)**：新增高水位软件 `OE (0x02)` 告警、`uart_out_armed` 自动重试及 `0x8F` 内每 32 bit 间隙轮询 |
| **P1** | `ftdi_mpsse.c:525` | SPI1 Mode-0 突发结束后将 TCK 停在低电平，若直接切 Mode-1 Bit-Bang (`0x2C`/`0x24`) 需保证空闲极性 | **按规范保持**：FTDI AN108 要求上位机切 Mode-1 前先通过 `0x80` 设置 TCK 空闲高电平，避免固件擅自插入额外时钟沿 |
| **P1** | `Bootloader/User/main.c:160` | Bootloader 主循环按键或 `End_Flag` 跳转前未复检 `USER_FLASH_Base` 固件有效性 | **已修复 (v1.2.1)**：抽取 `is_app_valid()` 在启动与主循环跳转前统一校验 |
| **P2** | `usbd_ftdi.c:673`, `cdc_uart.c`, `Bootloader/User/main.c:73-75` | `SIO_SET_LATENCY_TIMER` 未钳位 `0`；`cdc_uart_purge()` 未释放暂停的 OUT 端点；`IAP_2_APP()` 先关 USBFS 时钟再关 NVIC | **已修复 (v1.2.1)**：延迟定时器钳位 `>=1 ms`、`purge_tx` 同步恢复 OUT 接收、`IAP_2_APP()` 先关 NVIC 并清 pending 再关外设时钟 |

## 8. v1.5 扩展架构：12 路 MPSSE GPIO、WinUSB Bootloader V2.1.0 与 SWD-on-SPI2 预留

- **12 路 Channel A 扩展 MPSSE GPIO (`board_cfg.h` + `ftdi_mpsse.c`)**：在 Channel B 占用 USART2 串口的同时，Channel A 完整开放 `ADBUS4~7` (`0x80/0x81`) 与 `ACBUS0~7` (`0x82/0x83`) 共 12 路扩展 IO，均可通过独立宏配置端口/引脚/推挽或开漏/上拉或下拉；未启用引脚自动回退至影子寄存器与 Vivado 兼容掩码。
- **Bootloader V2.1.0 免驱 WinUSB (`VID=0x4348, PID=0x55E1`)**：在 USBHS 与 USBFS 驱动中集成 MS OS 1.0 WCID 描述符（`0xEE` `"MSFT100"`, `CompatID="WINUSB"`, `DeviceInterfaceGUID="{F710B007-4348-55E1-9A2B-1C3D5E7F9012}"`），避开旧 `0x55E0` 的 CH375 驱动；配套 C# WPF 高分屏工具 `tools/XLinkStudio/` 内置原生 WinUSB IAP 源码、可视化引脚/CMake 代码生成器及「硬件设计参考」标签页。
- **CMSIS-DAP SWD-on-SPI2 硬件加速预留**：`board_cfg.h` 预留 `SPI2`（`PB13=SWCLK`、`PB15=SWDIO`、`PB14=SWDIO_IN`、`PB12=SWD_nRST`），与 SPI1 JTAG (`PA4~7`)、USART2 (`PA2~3`) 及 USBHS (`PB6/PB7`) 零冲突，供下一阶段直接挂载 CMSIS-DAP。


## 9. v1.6+ 架构演进：XLink 三层 CMSIS-DAP v2 与硬件 `SPI2` 双线流水线加速

在 FT2232H 复合设备的 `MI_02`（WinUSB Bulk `EP5 0x85/0x05`，`bcdDevice=0x0701` + MS OS 2.0 BOS）上完整落地原生 **CMSIS-DAP v2.1**，与 `MI_00`（FT2232H JTAG/MPSSE）和 `MI_01`（UART）三路并发零冲突运行。

### 9.1 三层解耦与头文件集中配置 (`App/User/board_cfg.h`)
- **Layer 1 (`dap_transport_usb.c`)**：USB HS Bulk 传输层，管理 `DAP_PACKET_COUNT`（默认 `8U`）深度的 RX/TX 非阻塞环形队列（`8 × 512 B` RX + `8 × 512 B` TX = `8 KB` SRAM）。`extra_out_callback` 收包后立即 arm 下一空槽，`extra_in_callback` 发完立即提交下一响应，彻底消除 `PACKET_COUNT=1` 引起的 USB HS 125 us 微帧 RTT 空转。USB Reset 事件仅置位 `s_reset_pending`，延后至主循环 `dap_transport_poll()` 释放 PHY，避免 ISR 中关闭 `SPI2 SPE` 或与 `GPIOB->CFGHR` RMW 竞态。
- **Layer 2 (`dap_core.c`)**：平台无关 CMSIS-DAP v2.1 协议引擎，支持 `DAP_Info`（上报 `DAP_ID_PACKET_COUNT = DAP_PACKET_COUNT`）、`DAP_Transfer`、`DAP_TransferBlock`、`DAP_SWJ_*`、`DAP_SWD_*` 及多命令组合。
- **Layer 3 (`dap_phy_ch32v30x.c`)**：CH32V30x SWD 物理层，所有编译开关均集中在 `App/User/board_cfg.h` 第 7 节（可由 XLinkStudio 固化或 CMake `-D` 覆盖）：
  - `SWD_SPI_DUAL_WIRE`（`0`=单线 `PB14` Bit-Bang，`1`=双线 `PB15(SPI2_MOSI) --[330R~470R]--> SWDIO <-- PB14(SPI2_MISO)` + `PB13(SPI2_SCK)`）。
  - `DAP_PACKET_COUNT`（默认 `8U`，2 的幂，控制 USB HS 流水深度）。
  - `SWD_SPI_BURST_FAST`（默认 `1`，`>= 9 MHz` 开启 2 字节流水无缝 32-bit `SPI2` 突发与 `TransferBlock` 快速通道）。

### 9.2 硬件 `SPI2` 并发与时序关键设计经验
1. **高/低频分流防 `RX OVR` 与 TX 覆盖**：
   - `>= 9 MHz`（`/4, /8, /16`）时，32-bit 4 字节突发仅耗时 `0.89–3.56 us`（`< 3%` USB HS 微帧），在 4 字节突发窗口内短暂屏蔽 `USBHS_IRQn` 即可实现零字节间隙的 2 字节流水移位，同时完全杜绝三路并发下 USB ISR 抢占导致的 `SPI2 RX OVR` 死锁。
   - `<= 4.5 MHz`（`/32../256`）自动回退为无中断屏蔽的严格单字节在途模式（带 `TXE`/`RXNE`/`BSY` 有界超时），低于 `PCLK1/256`（`562.5 kHz`）自动回退 GPIO Bit-Bang。
2. **`PB13` 空闲极性与复位后 `RXNE` 处理**：CH32V307 `SPI2` 复位后 `RXNE` 可能默认置 1，`swd_spi_apply_config()` 在切换配置前后均排空 `RXNE`/`OVR`；从 GPIO 切回 `SPI2 AF_PP`（CPOL=1, CPHA=2Edge）前确认 `PB13 OUTDR=1`，消除 `DAP_SWJ_Pins` 拉低 `SWCLK` 后的伪 Start 上升沿。
3. **`DAP_TransferBlock` 块快速通道**：`dap_phy_swd_read_block()` / `write_block()` 在块入口一次预计算请求字节并完成 `OUTDR` 校验，连续字之间省去冗余 `swd_pins_gpio_tx()` 与每字函数调用，在 36 MHz 下实测 `pyOCD` 4 KB SRAM 写达 **2.14 MB/s**、原始 WinUSB 8 深度流水读写达 **1.07 MB/s**，且在真实外部 30 MHz MPSSE (`SPI1+DMA1`) + 1 Mbps UART 三路并发下 0 误码通过。


### 9.3 v1.7 微架构极限优化经验 (`feat/swd-spi2-turbo-2m`, 标称 `144 MHz` 突破 `2.0 MB/s`)
1. **无 `fence.i` 轻量化中断屏蔽**：WCH RISC-V SDK 的 `NVIC_DisableIRQ` 附带 `fence.i` 会清空 QingKe V4F I-Cache（`NVIC_EnableIRQ` 不带）；高频热路径改为直写 `PFIC->IRER/IENR`，单字节省数十周期。
2. **软件流水线隐藏 8-bit `Req` 移位空窗**：在 `dap_phy_swd_read_block()`/`write_block()` 中，读块在发下一字请求前先完成上一字的 7 指令内联奇偶校验（确保校验失败时绝不额外发出 AP/DP 请求），写 `SPI2->DATAR = req_byte` 后利用 32 周期移位窗口并行执行上一字写回（或写块当前字的字节组装与奇偶 `BSHR` 预计算）。
3. **CH32V307 硬件约束沉淀**：
   - `DAP_TransferBlock` 写数据偏移为 `req + 5`（非 4 字节对齐），QingKe V4F 禁止非对齐 `lw`，必须保持字节组装读取。
   - `SPI2` Master Mode 3 切回 GPIO 模式前必须轮询 `BSY == 0`（仅 `RXNE == 1` 不足以保证末位 SCK 释放完成）。
   - `DAP_MAX_PACKET_SIZE` 保持 `512 B`（1× USB HS Bulk MPS），避免多 MPS 包在精确 512 B 载荷下触发 ZLP/短包协议分歧；配合 `DAP_PACKET_COUNT = 8` 与 `dap_transport_poll()` 单次最多排空 4 包，在标称 `144 MHz`（`36 MHz` SWCLK）下异步 Overlapped WinUSB 实测达 **读 `1.92 MB/s` / 写 `2.02 MB/s`**，`OC_TEST_MHZ=168`（`42 MHz` SWCLK）下达 **读 `2.24 MB/s` / 写 `2.16 MB/s`**（OpenOCD 实测 `1.58–1.93 MB/s`）。


### 9.4 CMSIS-DAP 默认时钟策略与协议合规加固（v1.7.1）
1. **默认时钟与上位机动态调速规范**：
   - 固件上电默认 SWD 时钟设定为 **`1 MHz`**（`s_clock_hz = 1000000U`，对应 `SPI2 /256` = `562.5 kHz <= 1 MHz`），与 ARM 官方 DAPLink（`DAP_DEFAULT_SWJ_CLOCK = 1000000U`）及主流开源 CMSIS-DAP 固件保持一致，确保未主动下发时钟或低速/未锁 PLL 的目标芯片盲连必通。
   - 完整支持标准 `DAP_SWJ_Clock (0x11)` 命令，Keil MDK、OpenOCD、pyOCD、IAR、probe-rs 连接时均可由上位机动态调速；固件按 `PCLK1` 自动选取**不超过请求频率**的最大可用分频挡位（`/4, /8, /16, /32, /64, /128, /256` 及低频 Bit-Bang）。
2. **协议合规与跨芯片兼容性加固**：
   - **`ID_DAP_TransferAbort (0x07)` ISR 实时抢占**：`dap_transport_on_rx_isr()` 识别到 `0x07` 时直接置位 `transfer_abort` 并立即重装 OUT 端点（按 CMSIS-DAP 规范无响应包），可实时打断陷入长 `WAIT` 重试的传输。
   - **全挡位 ACK/TA 不超频**：`s_spi_fast_burst` 仅在 `clock_hz >= PCLK1/4`（标频 `>= 36 MHz`）开启，9 MHz / 18 MHz 走带 `s_delay_loops` 限速的常规路径，杜绝中低速挡位下 GPIO 拍出的 ACK/TA 脉冲超过主机设定频率。
   - **极速路径 1-nop $t_{ov}$ 采样裕量**：`>= 36 MHz` 快速读/写路径在 `SWCLK` 下降沿（`BCR`）与 `SWDIO` 采样（`INDR`）之间插入 1 条 `nop`（约 +7 ns 建立窗口），提升不同目标芯片 $t_{ov}$ 兼容性，吞吐损失 `< 1.5%`；同步补齐 `dap_phy_swd_write_block()` `count == 0` 提前返回。
3. **三接口满载并发冲突治理（v1.7.2，经三路独立代码审查闭环）**：
   - **CH32 USBHS 驱动加固（`usb_dc_usbhs.c`，同步提交至 `CherryUSB_Fork` `fix/ch32-usbhs-transfer-state` @ `48665e7e`）**：在 `USBD_IRQHandler()` 中单次快照 `INT_ST` 与 `RX_LEN`，对 `PID_OUT` 接收字节数按 `xfer_len` 钳位防无符号下溢；`DETECT` 总线复位清除待处理标志后立即 `return` 避免穿透至已清零的端点上下文；`TOG_OK == 0` 重复 OUT 重试不再永久卡死在 `NAK`；修复 `usbd_ep_is_stalled()` 位掩码误判、`usbd_ep_close()` 清 `ep_enable` 及 `usbd_ep_open()` 复位软件 TX toggle。
   - **UART 6 Mbps 抗突发与 DMA 仲裁隔离（`cdc_uart.h/.c` + `ftdi_mpsse.c`）**：将 `UART_RX_DMA_SIZE` 扩至 `8192 B`（6 Mbps 下由 `3.41 ms` 扩至 `13.65 ms` 裕量）、`UART_TX_RING_SIZE` 扩至 `4096 B`；将 `SPI1` RX/TX DMA 优先级降至 `High`/`Medium`，使 `USART2 RX (DMA1_Ch6)` 成为 `DMA1` 唯一 `VeryHigh` 通道；`uart_in_submit()` 与 `jtag_in_submit()` 均加 `USBHS_IRQn` 临界区保护，且仅在 `usbd_ep_start_write() == 0` 成功后翻转乒乓缓冲，杜绝偶发提交失败静默丢包。
   - **CMSIS-DAP 传输层自愈与公平让出（`dap_transport_usb.c` + `dap_phy_ch32v30x.c`）**：`dap_transport_poll()` 入口无条件执行幂等 `dap_try_kick_tx_locked()` / `dap_try_arm_rx_locked()` 并校验所有 `usbd_ep_start_read()` 返回值，单轮执行预算收紧为 `2` 包且每包后穿插 `cdc_uart_poll()`；`swd_spi_rx_u32_fast()` / `swd_spi_tx_u32_fast()` 等关中断热路径全部补齐有界超时计数（`2000` 次），保证 `USBHS_IRQn` 绝不漏恢复。


## 10. FTDI 驱动私有 Vendor 请求分析、免驱升级通道演进与 IAP 尾页防呆设计（2026-12-22）

### 10.1 Windows 官方 FTDI 驱动 (`ftd2xx.dll` / `ftdibus.sys`) 二进制分析结论
针对本机 Windows 官方驱动 `C:\Windows\System32\ftd2xx.dll`（`v3.2.21.1` / CDM `2.12.36.20`）与内核驱动 `C:\Windows\System32\drivers\ftdibus.sys`（`v2.12.36.20`）进行只读导出表与分发逻辑分析，确认：
1. **D2XX 未文档化 `FT_VendorCmd*` 接口的隐藏芯片白名单限制（实机实锤）**：`ftd2xx.dll` 虽导出了 `FT_VendorCmdGet/Set[Ex]` 4 个未文档化接口（4 参数签名，底层映射到固定 `bRequest = 0x20..0x23`），但实机在 `FT2232H`（`bcdDevice = 0x0700`）上调用均立即返回 `FT_IO_ERROR (4)`。进一步反汇编 `ftdibus.sys v2.12.36.20` IOCTL 分发入口（`0x14000bce2..0x14000bd45` 与 `0x14000bc00..0x14000bc21`）证实：驱动在发 USB 包之前硬编码校验 `bcdDevice & 0xFF00` 白名单（仅放行 `0x1000 / 0x1400..0x1600 / 0x1800 / 0x1900 / 0x2100 / 0x2700` 等 FT-X / FT4222 / HP 系列），对 `FT2232H (0x0700)` 与 `FT232H (0x0900)` 直接在内核态返回 `STATUS_UNSUCCESSFUL (0xC0000001)`。
2. **`ftdibus.sys` 不支持任意 `bRequest`，且 `0x93`/`0x95` 已被驱动内部占用**：遍历 `ftdibus.sys` 全部 26 处 EP0 Vendor 控制传输调用（统一经内部函数 `0x14000caa4`），不存在用户态自由指定 `bRequest` 的透传 IOCTL；并且 `bRequest = 0x93`（`0x14000b936`）与 `0x95`（`0x14000bb0c`）已被 FTDI 驱动自身占用（EEPROM/配置类请求）。
3. **官方公开 `FT_ReadEE` (`0x90`) / `FT_WriteEE` (`0x91`) 透传 16-bit `wIndex`**：实机实测证实，`FT_ReadEE(h, dwWordOffset, &wVal)` 与 `FT_WriteEE(h, dwWordOffset, wVal)` 在 `FT2232H` 上将完整 16-bit `wIndex` 与 16-bit `wValue` 原样下发至 EP0 且不做长度截断；而真实 93C46/56/66 EEPROM 仅占 `0x0000..0x007F`（128 words），高位地址空间完全空闲。

### 10.2 免驱升级与版本查询通道决策（最终采用 EEPROM 超越界 EP0 `0x90`/`0x91` 通道）
综合驱动逆向、实机验证与协议合规要求，固件在 `App/User/usbd_ftdi/usbd_ftdi.h` 中通过 3 个编译开关明确治理各通道（已彻底移除对 FT2232H/FT232H 不可用的 `0x20`–`0x23` 死代码与宏）：
- **`FTDI_ENABLE_EEPROM_EXT_CMD`（默认 `1`，主通道）**：采用官方公开标准 API `FT_ReadEE (0x90)` / `FT_WriteEE (0x91)` 的超越界地址空间，全 FTDI 型号/全操作系统/全驱动版本通用、纯 EP0 控制传输、不切入也不打断 MPSSE/JTAG/UART 数据通路：
  - **版本查询**：`FT_ReadEE(h, 0x5A00..0x5A07, &word)` → 连续读 8 words（16 B，小端映射 `ftdi_fill_version_info()` 帧 `AC F0 <app_ver> <bl_ver> <hw_flags> <extra_intf> <uid_be> <is_hs> 55`，实测总耗时 `3.11 ms`）。
  - **无侵入诊断遥测**：`FT_ReadEE(h, 0x5A10..0x5A14, &word)` → 只读返回 `BKP_DR3`（SOF 看门狗累计次数）、`BKP_DR4`（冻结 `FRAME_NO`）、`BKP_DR5`（`SUSPEND|MIS_ST`）、`BKP_DR6`（跨复位连续恢复预算 `0..2`）及 `g_jtag_spi_tmo_cnt`（低 16 位）；`FT_WriteEE(h, 0x5A1F, 0xC1EA)` 在主循环清零诊断计数。
  - **跳转 Bootloader**：`FT_WriteEE(h, 0x5AA5, 0xB007)` → 需同时匹配 16-bit 地址与 16-bit 魔术字（32-bit 联合校验，错值安全忽略），延迟 25 ms 待 EP0 Status ACK 后复位进 Bootloader。
  - **软复位**：`FT_WriteEE(h, 0x5AA4, 0x5253)` → 延迟 25 ms 后软复位重启。
- **`FTDI_ENABLE_LEGACY_EP0_93_95`（默认 `0` 关闭）**：停用历史私有 EP0 请求 `0x93` / `0x94` / `0x95`，原因：`0x93`/`0x95` 与 `ftdibus.sys` 内部 `bRequest` 重号，且 D2XX 驱动无法下发任意 `bRequest`。
- **`FTDI_ENABLE_MPSSE_CUSTOM_F0`（默认 `0` 关闭）**：停用历史 MPSSE 带内 `0xF0` 通道，原因：严格按 FTDI AN_108 §3.1，未知高位指令应立即返回 `0xFA <opcode>` 而不吞后续字节，且带内方式要求设备先切入 MPSSE 模式。关闭后 `0xF0` 严格回 `0xFA 0xF0`；`XLinkStudio`（`D2xxNative.cs`）优先调用 `FT_ReadEE`/`FT_WriteEE`（跳 Bootloader 前先探针读 `0x5A00 == 0xF0AC`），面对老固件自动回退 `0xF0`。

### 10.3 Bootloader V2.1.1 IAP 尾页漏写根因与防呆加固
- **故障根因**：2026-12-22 在 `A7_CH32V305`（`XL19E80D`）通过 WCH-Link 只读 attach 确认，Flash 恰好在最后一个 256 B 页边界 `0x0800A700` 断层，整页残留旧固件机器码。由于链接脚本将 `.data` 初值段（132 B，`0x0800A724~A7A8`）排布在镜像最末尾，开机 `.data` 拷贝把旧指令码拷入了 `jtag_in_ep` / `jtag_out_ep`，导致 CherryUSB EP1 IN / EP2 OUT 回调指针均为 `NULL`（而运行期赋值的 UART 通道仍正常）。
- **结构性缺陷**：旧版 `Bootloader/User/iap.c`（承袭 WCH 例程）仅在首次收到 `CMD_IAP_VERIFY` 时才把 `Fast_Program_Buf[0..CodeLen-1]` 中不足 256 B 的尾页补 `0xFF` 刷入 Flash，而 `CMD_IAP_END` 分支直接清零 `CodeLen = 0` 并放行跳转。一旦任何上位机脚本跳过 `CMD_IAP_VERIFY` 直接发 `CMD_IAP_END`，最后 `1~255 B` 会静默丢失。
- **V2.1.1 防呆修复**：抽取公共 `iap_flush_pending_page()`，在 `CMD_IAP_VERIFY` 首次进入与 `CMD_IAP_END` 入口**双保险强制刷出残留尾页**（USB 与 UART IAP 同步修复）；若尾页刷写越界或失败，`CMD_IAP_END` 返回 `ERR_ERROR`、保持 `BKP_UPGRADE_DIRTY` 并拒绝跳转 App。

### 10.4 CH32V30x USBHS 驱动加固与 SOF 看门狗自动恢复机制（2026-12-23）
针对 CH32V307 偶发“CPU 主循环正常但 USBHS `FRAME_NO` 停滞与通信失效”的现象（完整调查、证据分级与审计记录见 [docs/USBHS_PHY_FREEZE_INVESTIGATION.md](USBHS_PHY_FREEZE_INVESTIGATION.md)），同时落实底层的 P0 驱动卫生修复与上层的 P1 SOF 看门狗自动恢复：
1. **P0 底层驱动与临界区修复**（`usb_dc_usbhs.c`、`usb_ch32_usbhs_reg.h`、`cherryusb_port.c`、`ftdi_mpsse.c`）：
   - 新增不可被 `-Os` 消除的 `usbhs_busy_delay()`（`volatile` 计数 + `nop`），替代原被优化消除的 `phy_delay` 延时循环，并在 `usb_dc_low_level_init()` 中增加 200 µs PLL 锁定等待。
   - 修正初始化中断时序：将 `NVIC_EnableIRQ(USBHS_IRQn)` 拆出至 `usb_dc_low_level_irq_enable()`，严格在清零 `INT_FG`、就绪 EP0 之后且拉高 `USBHS_DEV_PU_EN` 之前开启中断；实现完整的 `usb_dc_deinit()`（关中断、断 D+、置 `FORCE_RST`、关 USBHS PHY PLL 与时钟）。
   - 修正 `USBHS_LINESTATE_MASK` 位掩码定义为 `(3 << 4)`，在 `USBD_IRQHandler()` 中增加 `ep_idx >= USB_NUM_BIDIR_ENDPOINTS` 越界防护，并为 `ftdi_mpsse.c` 关 USB 中断的 36 MHz 短包快路径补齐有界超时（`2000` 次）。
2. **P1 顶层 USBHS SOF 看门狗（`ftdi_usbhs_sof_wdg_poll()` in `usbd_ftdi.c`，仅在 `main()` 顶层轮询）**：
   - **判定与防误触发**：以不小于 `50 ms` 的采样间隔读取 `USBHSD->FRAME_NO`，仅在 `g_usb_configured == 1`、`!g_usb_suspended`、`DEV_AD != 0`、`pending_reset_mode == 0`、`!(MIS_ST & (SUSPEND | BUS_RESET))`、脱离事件 250 ms 宽限期且已观测到至少一次 `FRAME_NO` 推进（`s_seen_active == 1`）后武装；连续 `60` 次（正常调度下名义约 `3.0 s`）无变化并二次复核通过后触发。
   - **自愈动作与跨复位取证**：将累计触发次数、冻结 `FRAME_NO` 及 `(SUSPEND << 8) | MIS_ST` 写入备份寄存器 `BKP_DR3 / BKP_DR4 / BKP_DR5`（不与 Bootloader 的 `BKP_DR1/DR2` 冲突），随后调用 `usb_dc_deinit(0)` 等待名义 `60 ms` 并执行 `NVIC_SystemReset()`（当前 WCH SDK 未公开定义 USBHS 专用 `RCC->AHBRSTR` 复位位，且实测路径中系统复位方案 2/2 稳定恢复通信）。可通过 `-DUSBHS_SOF_WDG_ENABLE=0` 关闭。
