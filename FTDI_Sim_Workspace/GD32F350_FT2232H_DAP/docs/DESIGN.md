# GD32F350_FT2232H_DAP 详细开发与架构设计文档

> **目标 MCU**：GD32F350G8（ARM Cortex-M4，64 KB Flash，8 KB SRAM，USBFS DWC2 12 Mbps，4 组物理端点 `EP0–EP3`，1,280 B 单口共享 FIFO SRAM）  
> **代码基线**：`FTDI_Sim_Workspace/GD32F350_FT2232H_DAP`（Commit `c143dbb`）  
> **最后更新**：2026-12-22

---

## 1. 工程定位与边界

`GD32F350_FT2232H_DAP` 是面向 **GD32F350G8 (QFN28)** 低成本小封装 MCU 打造的自包含二合一调试器固件，单芯片同时提供：
1. **FT2232H Channel A (`MI_00`)**：兼容 Xilinx Vivado `hw_server` / `xsdb` / Vitis / OpenOCD `ftdi` 的硬件 SPI0 加速 JTAG MPSSE。
2. **WinUSB CMSIS-DAP v2 (`MI_02`)**：兼容 OpenOCD / pyOCD / Keil / Probe-RS 的免驱 ARM SWD 调试接口。

**工程边界原则**：
- 自包含完整 `gd32_bsp/`（标准外设库 + `CherryUSB_Fork` `gd32-dwc2` 驱动）与 `third_party/CherryUSB/`，不反向修改原 CH32 `App/`、`CherryUSB_Fork` 或 `CH32V_WCH_LINKE_RE`。
- 与同系列 `GD32F350_DAPLink`、`GD32F350_WCHLinkE` 共享同一套 QFN28 统一硬件引脚映射（见 `GD32Projs/HARDWARE_PINOUT_GD32F350G8.md`），一块 PCB 可通刷三套固件。

---

## 2. 系统架构与内存预算（8 KB SRAM 瘦身）

GD32F350G8 仅有 **8 KB SRAM**，而标准 CherryUSB + newlib 默认配置极易超限。本工程通过以下设计将总静态+栈占用压至 **5.07 KB (63.3%)**：

| 优化项 | 配置位置 | 效果 |
|---|---|---|
| 链接脚本裁剪 | `gd32_bsp/ldscripts/gd32f3x0_flash.ld` | `__heap_size = 0`，`__stack_size = 1K`（节省 2,048 B） |
| USBFS 端点数裁剪 | `User/usbd_ftdi/usb_config.h` | `CONFIG_USBDEV_EP_NUM = 4`，`CONFIG_USBDEV_REQUEST_BUFFER_LEN = 256` |
| 关闭 stdio/printf | `User/usbd_ftdi/usb_config.h` + `CMakeLists.txt` | `CONFIG_USB_PRINTF` 置空，使用 `--specs=nano.specs --specs=nosys.specs`，消除 `_impure_data` / `__sf` |
| DAP 缓冲单包化 | `User/board_cfg.h` | `DAP_PACKET_COUNT = 1U`（同时解决单口 FIFO 并发冒险与节省 SRAM） |

**当前 Release (`-Os`) 编译结果（`c4abb22`）**：
- `text = 25,860 B`、`data = 92 B`、`bss = 4,072 B`
- Flash 占用 `25,952 B / 65,536 B`（39.6%）
- SRAM 占用 `4,164 B (data+bss) + 1,024 B (stack) = 5,188 B / 8,192 B`（63.3%，留有 ~3 KB 裕量）

---

## 3. 时钟树设计与默认 120 MHz 选型 (`User/gd32_platform.c`)

GD32F350 的 USBFS 外设要求精确 **48.0 MHz** 时钟，来自主 PLL 的 `1 / 1.5 / 2 / 2.5 / 3 / 3.5` 分频。本工程以 8 MHz 外部晶振（`HXTAL`）为基准，支持 4 挡编译期主频（`GD32_SYSCLK_MHZ`）：

| `GD32_SYSCLK_MHZ` | PLL 倍频 (`8M × N`) | USBFS 分频 | USBFS 时钟 | `SPI0` 常用高频挡 (`APB2 / 2^k`) | 定位说明 |
|---:|---|---|---:|---|---|
| `96` | ×12 | `PLL / 2` | 48.0 MHz | 24.0 / 12.0 / 6.0 MHz | 官方规格上限（安全回退挡） |
| **`120`（默认）** | **×15** | **`PLL / 2.5`** | **48.0 MHz** | **30.0 / 15.0 / 7.5 MHz** | **默认甜点主频**：仅微超 108 MHz 规格 11%，`SPI0 / 4` 精确命中 Vivado **30.0 MHz** 标准挡 |
| `144` | ×18 | `PLL / 3` | 48.0 MHz | 36.0 / 18.0 / 9.0 MHz | 中度超频实验挡 |
| `168` | ×21 | `PLL / 3.5` | 48.0 MHz | 42.0 / 21.0 / 10.5 MHz | 高频超频实验挡 |

- **为何默认 120 MHz**：96 MHz 下 `SPI0` 最高仅 24 MHz 且无法精确命中 15/30 MHz Vivado 标准挡位；120 MHz 仅超出官方 108 MHz 标称约 11%，实板室温下长时 30 MHz 连续下载与并发压测完全稳定，且 `SysTick`、`jtag_set_delay()`、`dap_phy_set_clock()` 均已按 `SystemCoreClock` 自动适配。如需严格遵循 datasheet 上限，编译时加 `-DGD32_SYSCLK_MHZ=96` 即可一键切回。

---

## 4. 4 端点 USB 复合架构与 320-Word FIFO 映射

### 4.1 端点布局（突破 `ftdibus.sys` 硬编码限制）

Windows 官方 FTDI 驱动 `ftdibus.sys` 对 `PID=0x6010 (FT2232H)` 硬编码了端点号：`MI_00` 必须为 `0x81 / 0x02`，`MI_01` 必须为 `0x83 / 0x04`，强行重排会导致设备管理器报 `Code 10 (0xC0000182)`。

GD32F350 物理上仅有 4 组双向端点（`EP0–EP3`），无硬件 `EP4`。本工程采用经实板验证的“**交叉复用空闲半双工槽位 + 哑巴 `MI_01` 占位**”方案：

| USB 接口 | 绑定驱动 | 声明端点 | 物理映射 | 说明 |
|---|---|---|---|---|
| **Control** | 系统枚举 | `EP0 (0x00 / 0x80)` | `EP0` | 标准控制、FTDI Vendor 请求、MS OS 2.0 BOS |
| **`MI_00` (Port A)** | `ftdibus.sys` | `0x81 (IN)`, `0x02 (OUT)` | `EP1 IN`, `EP2 OUT` | FT2232H MPSSE JTAG |
| **`MI_01` (Port B)** | `ftdibus.sys` (VCP 关闭) | `0x83 (IN)`, `0x04 (OUT)` | **哑巴占位** | 仅描述符声明；`usb_dc_dwc2.c` 忽略超界 `EP4`；模拟 EEPROM 关闭 Port B VCP 防止空 COM 口 |
| **`MI_02` (DAP v2)** | `WINUSB.SYS` (MS OS 2.0) | `0x01 (OUT)`, `0x82 (IN)` | `EP1 OUT`, `EP2 IN` | 复用 `EP1` OUT 槽与 `EP2` IN 槽，零冲突 |

### 4.2 320-Word (1,280 B) 硬件 FIFO 静态分配 (`User/usbd_ftdi/usb_config.h`)

| FIFO 分区 | 宏配置 | 大小 (Bytes / Words) | 用途 |
|---|---|---:|---|
| 公共 RX FIFO | `CONFIG_USB_DWC2_RXALL_FIFO_SIZE` | `512 B` (`128w`) | `EP0/EP1/EP2` 所有 OUT 包与状态字 |
| `EP0` TX FIFO | `CONFIG_USB_DWC2_TX0_FIFO_SIZE` | `128 B` (`32w`) | 控制传输描述符 / Vendor 应答 |
| `EP1` TX FIFO | `CONFIG_USB_DWC2_TX1_FIFO_SIZE` | `320 B` (`80w`) | `MI_00` JTAG `0x81` TDO 回传 |
| `EP2` TX FIFO | `CONFIG_USB_DWC2_TX2_FIFO_SIZE` | `320 B` (`80w`) | `MI_02` WinUSB DAP `0x82` 应答 |
| `EP3` TX FIFO | `CONFIG_USB_DWC2_TX3_FIFO_SIZE` | `0 B` (`0w`) | 未使用 |
| **合计** | — | **`1,280 B` (`320w`)** | **100% 精确贴合硬件上限** |

---

## 5. GD32F350 USBFS 单口 FIFO 并发冒险与软件加固（关键踩坑总结）

### 5.1 硬件物理根因
GD32F350 的 Synopsys DWC2 USBFS 内核内置 1,280 B **单口共享 FIFO SRAM**，且无 USB DMA（纯 CPU PIO 读写）。当 SIE 正在向 RX FIFO 写入高频 Bulk OUT 包、同时 CPU 在 TX FIFO 写入/提交 IN 包时，高频并发会触发 SIE 级 FIFO 访问冒险，表现为：
- **现象 A（SWD 高速全双工）**：启用零延迟快路径后，`DAP_PACKET_COUNT > 1` 导致多包 IN/OUT 重叠，偶发丢包或应答错序。
- **现象 B（15/30 MHz FPGA 码流 `CRC_ERROR` / `PCFG_INIT=0`）**：在 2.08 MB `0x19` 纯发送码流期间，尽管没有任何 TDO 数据要回传，`ftdi_timer_handle()` 仍每 16 ms（Latency Timer 到期）向 `EP1 IN` 提交一个 2 字节空 `STATUS_WORD` (`0x32 0x60`)。在 15/30 MHz 下 `EP2 OUT` 以 ~14–15 pkt/ms 满载冲刷 RX FIFO，空 `EP1 IN` 提交与之碰撞，极小概率破坏 1 字节 OUT 码流，导致 Zynq 内部配置状态机报 `DEVCFG.STATUS = 0x40000A20`（`CRC_ERROR`, `PCFG_INIT=0`, `DONE=0`）。

### 5.2 四层软件加固方案（应用层闭环，无需改动 `CherryUSB_Fork`）

| 加固点 | 文件 | 实现机制 |
|---|---|---|
| **1. 推迟空 2B `EP1 IN` 状态包** | `User/usbd_ftdi/usbd_ftdi.c` | 在 `ftdi_timer_handle()` (`#ifdef BOARD_GD32F350G8`) 中，只要 `jtag_resp_size <= 2`（无待发 TDO 数据）且 `EP2 OUT` 仍在忙（`jtag_out_full[0] \|\| jtag_out_full[1] \|\| m_state != MPSSE_IDLE`），就将 `ftdevs[0].timeout` 顺延而非提交空 2B `EP1 IN`。2 MB 码流期间 `EP1 IN` 零触发，**彻底根除 15/30 MHz FPGA `CRC_ERROR`**。 |
| **2. WinUSB DAP 严格半双工** | `User/board_cfg.h` + `User/dap/dap_transport_usb.c` | `DAP_PACKET_COUNT = 1U`（单包 1-in-flight），且关键队列/状态更新全程加 `PRIMASK` 关中断锁，避免 SWD 高频下 IN/OUT 重叠。 |
| **3. 端点异常自愈与毫秒滴答** | `User/gd32_platform.c` | 维护 `g_ms_tick` 并保留 `usbd_dwc2_in_recover(0)` / `usbd_dwc2_out_recover(0)` 钩子（实测正常工况下 `g_out_discard_bytes = 0`, `g_in_recov = 0`）。 |
| **4. 跨平台边界确认** | — | CH32V307 使用独立 DMA 的 USBHS 控制器，不存在单口共享 FIFO 碰撞；`CherryUSB_Fork` (`usb_dc_dwc2.c`) 亦无需任何 PR 修改。 |

---

## 6. JTAG MPSSE 硬件 `SPI0` 加速引擎 (`User/usbd_ftdi/ftdi_mpsse.c`)

1. **RX/TX 双缓冲流水（`spi1_dma_burst`）**：
   - 全双工路径利用 `SPI0` 内部 TX 缓冲 + 移位寄存器深度，预填首字节后循环执行“写下一字节 -> 等 `RBNE` -> 读回上一字节”，将 30 MHz 全双工 BYPASS 推至 **`450.0 KiB/s`**（0 误码）。
   - **尾字节保护（`c4abb22` 修复）**：TX-only 路径发送完最后一个字节后，**必须先等 `SPI_STAT_TBE == 1`，再等 `SPI_STAT_TRANS == 0`**，然后才切回 GPIO。若仅等 `TRANS`，在 USBFS ISR 抢占或写入后立即轮询的窗口下可能漏掉最后一字节移位，导致码流截断。
2. **`sck_only` 零毛刺模式（移植自 CH32）**：
   - 执行仅输出时钟不改写 TDI 的指令（`0x8F`、`0x4B` Run-Test/Idle 合并）时，仅将 `PA5 (SCK)` + `PA6 (MISO)` 切至 `AF0`，**保持 `PA7 (TDI)` 为静态 GPIO 推挽输出**，杜绝切回 AF0 瞬间 MOSI 输出默认电平导致的 TDI 毛刺。
   - **GD32F350 Cortex-M4 特殊注意**：与 STM32F1/CH32 浮空输入即可给 SPI MISO 不同，GD32F350 必须将 `PA6` 显式配置为 `AF0` 才能让 `SPI0` 正确采样 TDO。
3. **`0x4B` 内联快路径与 Run-Test/Idle 合并**：
   - 对 Vivado `xsdb` 高频下发的短 TMS 切换（`0x4B`）走内联快路径，并将连续无数据 `TMS=0` 空闲时钟合并为 `SPI0` 硬件突发，使 `xsdb` PS OCM 4 KiB 读速提升 **+42%～+49%**（6 MHz `60.6 KiB/s`、15 MHz `63.5 KiB/s`）。

---

## 7. 独立 SWD 引擎 (`User/dap/dap_phy_gd32f350.c`)

- **为何 `PB6/PB7` 使用 GPIO Bit-Bang**：GD32F350G8 QFN28 封装中 `PB6/PB7` 无任何 SPI 复用功能，且芯片仅有一组可用 `SPI0`（已分配给 `PA4–PA7` JTAG），因此独立 SWD 采用极速 GPIO Bit-Bang 实现。
- **零延迟展开快路径 (`swd_transfer_fast()`)**：
  - 当主机请求高速 SWCLK（`delay_cycles == 0`）时，绕开通用延时分支，直接通过寄存器 `GPIO_BOP` / `GPIO_BC` / `GPIO_ISTAT` 展开 8-bit 请求、3-bit ACK、32-bit 数据与奇偶位收发，在 120 MHz 下实现约 6–8 MHz 有效位翻转。
  - **跨芯片兼容加固**：在 SWD **写路径**末尾强制补齐 `>= 2` 个空闲周期（读路径零额外开销），兼容 AG32VF303 等需要写后空闲时钟推进内部 AP/DP 事务的目标芯片。
  - **实测提速**：OpenOCD 写 STM32G031 SRAM 由 `149.6` 提至 **`215.7 KiB/s` (+44%)**，读 64 KiB Flash 由 `144.3` 提至 **`217.6 KiB/s` (+51%)**；pyOCD 写 `180.1 KiB/s` (+29%)、读 `183.8 KiB/s` (+41%)。

---

## 8. 实机验证覆盖与已知硬件边界

### 已通过的全量验证
- **FPGA JTAG 下载与启动**：Vivado 2023.1.1 Hardware Manager `program_hw_devices` @ 30 MHz（`2,319 ms`, `877.5 KiB/s`, `DONE=1, CRC_ERROR=0`）+ `boot_hw_device`（`260 ms`, 成功）；`xsdb fpga -f` 6/15/30 MHz 全扫频 + 30 MHz 5 连烧 **5/5 PASS**（`679–875.7 KiB/s`）。
- **Zynq-7020 真实 QSPI Flash 擦写校验**：在带 Winbond `W25Q256` (`JEDEC_ID=0x1940EF00`, 32 MB) 的 `XC7Z020` 板卡上以 **30 MHz** 完成 4 KiB 备份 → 擦除查空 (`86 ms`) → 写入校验 (`2,717 ms / 2,463 ms`, 0 误码) → 无损还原全闭环（`scripts/test_zynq7020_qspi_gd32.tcl`）。
- **底层 MPSSE 位精确度**：512 KB `0x39` 全双工 BYPASS @ 6/15/30 MHz **0 误码**；2 MB `0x19` 纯发送 @ 6/15/30 MHz 各 3 轮 **9/9 PASS**（30 MHz **`930.5 KiB/s`**，达 USB 1.1 FS 19 pkt/ms 规范极限的 78.4%）。
- **SWD 调试、烧录与 Flash 启动**：STM32G031 1–36 MHz 扫频 100% 通过、400 KiB 连续压测 0 误码、4 KiB Flash 无损擦写校验（写 `31.12 KiB/s` / 校验 `163.19 KiB/s`）及 `reset` 后从 Flash 正常运行验证通过。
- **双口重负载真并发**：`verify_dual_jtag_swd.py` (`0.38 s`, 20/20 + 20/20 PASS)；**双口 Flash 同时并发**：`71CCCBA` 30 MHz Zynq-7020 QSPI Flash 4 KiB 擦写校验与 `GD71CCCBW` 连续 4/4 轮 STM32G031 Flash 擦写同时运行 0 误码、0 断连。

### Windows 驱动排障提示（`WinUsb Device` 名称异常）
- 若在设备管理器中看到 `MI_02` 显示为通用 `WinUsb Device` 而非 `XLink GD32 CMSIS-DAP v2`，通常是本机预先安装过第三方通用 `winusb.inf`（如 DJI / Windows Phone 等）抢占了 `USB\MS_COMP_WINUSB` 兼容 ID。在设备管理器中右键该设备 → 更新驱动程序 → 浏览计算机 → 从列表中选取微软原生 **`WinUSB 设备` (`Microsoft / winusb.inf`)** 即可恢复显示 `XLink GD32 CMSIS-DAP v2`。
