# Changelog

All notable changes to `FTDI_Sim_Workspace` (CH32V30x FT2232H/FT232H USB-JTAG, UART & CMSIS-DAP v2 Emulator) are documented in this file.

## [v1.8.2] - 2026-12-23

### Fixed & Hardened
- **CH32V30x USBHS 驱动 P0 缺陷修复** (`App/third_party/CherryUSB/port/ch32/ch32hs/usb_dc_usbhs.c`, `usb_ch32_usbhs_reg.h`, `App/User/usbd_ftdi/cherryusb_port.c`, `ftdi_mpsse.c`):
  - 修复 `usb_dc_init()` 中 `phy_delay` 延时循环被 `GCC -Os` 优化消除的问题，改为不可优化的 `usbhs_busy_delay()`（~25 µs 复位脉宽 + ~12 µs PHY 挂起脉冲 + ~500 µs 稳定窗口）并在 `usb_dc_low_level_init()` 补足 200 µs PLL 锁定等待。
  - 修复 `USBHS_IRQn` 过早使能时序（拆出 `usb_dc_low_level_irq_enable()`），补齐真正断开物理总线的 `usb_dc_deinit()` + `usb_dc_low_level_phy_off()`，修正 `USBHS_LINESTATE_MASK (3 << 4)` 掩码与 `USBD_IRQHandler()` 端点越界检查，为 `ftdi_mpsse.c` 关 USB 中断短包轮询补齐有界超时。
- **USBHS SOF 看门狗自愈与实机故障注入验证** (`App/User/usbd_ftdi/usbd_ftdi.c`, `App/User/main.c`):
  - 在 `main()` 顶层新增 `ftdi_usbhs_sof_wdg_poll()`（50 ms 采样 × 60 = 3.0 s 连续冻结判定，带 Suspend/Bus Reset/未枚举/IAP/250 ms 宽限期防误触发护栏），触发时将取证快照写入跨复位备份寄存器 `BKP_DR3/4/5`，断开 D+ 60 ms 后执行 `NVIC_SystemReset()` 彻底复位 USBHS PHY 域；在 `XL1549C1W` 上经真实故障注入实测 100% 自动重枚举恢复。

### Verified
- **SWD 硬件复位引脚 (`PB12 -> nRST`) 实机验证**：`XL1549C1W` 连 `GD32F350G8`，经 OpenOCD 0.12.0 与 pyOCD 读取 `RCU_RSTSCK`（`0x04000000`, `EPRSTF=1`）确认 `connect_assert_srst`、纯硬件 `SRST` 与 `DAP_SWJ_Pins` 开漏回读全通。
- 同步完成四目标零警告构建、`PMODMaster` (`1549C1A`) 与 `A7_CH32V305` (`19E80DA`) 双板实机升级，以及 `docs/TEST_REPORT.md` / `docs/DESIGN.md` 更新。

## [v1.8.1] - 2026-12-22

### Fixed & Hardened
- **Bootloader V2.1.1 IAP 尾页漏写防呆修复** (`Bootloader/User/iap.h`, `Bootloader/User/iap.c`):
  - 根因定位（`A7_CH32V305` WCH-Link 只读取证）：旧版 Bootloader 仅在首包 `CMD_IAP_VERIFY` 时刷出 `< 256 B` 残留尾页，`CMD_IAP_END` 直接清零 `CodeLen` 放行跳转，导致跳过 `VERIFY` 的非 256 B 对齐升级丢失镜像末尾 `.data` 初值段。
  - 抽取统一 `iap_flush_pending_page()`，在 USB 与 UART 通道的 `CMD_IAP_VERIFY` 与 `CMD_IAP_END` 双入口强制补 `0xFF` 刷出残留尾页；失败或越界时保持 `BKP_UPGRADE_DIRTY` 并拒绝跳转。
- **免驱 EP0 管理通道迁移至官方公开 `FT_ReadEE`/`FT_WriteEE` 超越界地址** (`App/User/usbd_ftdi/usbd_ftdi.h`, `usbd_ftdi.c`, `ftdi_mpsse.c`, `tools/XLinkStudio/Services/D2xxNative.cs`):
  - 新增 `FTDI_ENABLE_EEPROM_EXT_CMD=1`：`FT_ReadEE(0x5A00..0x5A07)` 读 16 B 版本帧（`3.11 ms`，无需切入 MPSSE），`FT_WriteEE(0x5AA5, 0xB007)` 免驱跳 Bootloader，`FT_WriteEE(0x5AA4, 0x5253)` 软复位；同步更新 `XLinkStudio`（对旧固件自动回退 MPSSE `0xF0`）。
  - 新增宏控关闭 `FTDI_ENABLE_LEGACY_EP0_93_95=0`（`0x93`/`0x95` 被 `ftdibus.sys` 内部占用）与 `FTDI_ENABLE_MPSSE_CUSTOM_F0=0`（严格遵循 FTDI AN_108 §3.1，`0xF0` 立即回 `0xFA 0xF0`）；移除实测被 `ftdibus.sys` `bcdDevice` 白名单拦截 FT2232H/FT232H 的 `0x20`–`0x23` 死代码。

### Optimized
- **MPSSE / `xsdb` 6 项微优化** (`App/User/usbd_ftdi/`, `App/User/dap/`):
  - `PFIC->IRER/IENR` 轻量中断屏蔽、热路径内联 `jtag_write_fast()`/`jtag_write_bulk4_fast()`、主循环空闲快跳、`GPIOA->CFGLR` 单次写恢复、36 MHz 短包 2-in-flight 流水线与 `MPSSE_IDLE` 快路径条件合并；`PMODMaster` Vivado `xsdb` 30 MHz 4 KiB OCM 读提升至 **`264.8 KiB/s`**（+17.9%，较初期基线累计 +93.1%）。

### Updated
- 同步更新 `docs/DESIGN.md`（第 10 章 FTDI 驱动逆向、免驱通道决策与 IAP 尾页防呆）与 `docs/TEST_REPORT.md`（§21.6.3–§21.6.4，含 `A7_CH32V305` 与 `PMODMaster` 实机全链路验证）。

## [v1.8.0] - 2026-12-21

### Added & Verified
- **跨芯片 SWD 全挡位兼容与极限实测** (`docs/TEST_REPORT.md` §18–§20, `scripts/stm32/`, `scripts/ag32/`, `bench/ag32vf303_pll_test/`):
  - **AG32VF303 (RISC-V + FPGA)**：定位并修复自定义 SW-DP 写后缺 `idle` 导致的 `agrv_openocd` 连接失败（仅对 SWD 写路径强制 `idle >= 2`，读路径零损耗）；背靠背对比商业 `LuatOS Air32 MINI DAPLink`（默认连接失败）验证 XLink 开箱直连优势；存档 200 MHz PLL 基准工程，实测 200 MHz PLL 下 `agrv_openocd` 稳定上限由 `1.0 MHz` 提升至 **`9.0 MHz`**（64 KiB SRAM 写 **`447.6 KiB/s`, +9.6×**，校验 **`5,818.2 KiB/s`**，16 KiB Flash 擦写校验全通，`36 MHz` 最小 `idle` 从 `32` 降至 `4`）。
  - **STM32G031 (Cortex-M0+)**：完成 `1.0 ~ 36.0 MHz` 全挡位 pyOCD/OpenOCD 扫频与 Flash 擦写校验（36 MHz 稳定上限，OpenOCD 64 KiB Flash 回读 `1,251.8 KiB/s`），补全 RP2040 (`48 MHz`) > GD32F350 (`42 MHz`) > STM32G031 (`36 MHz`) > AG32VF303 四芯片对照矩阵。
  - **OpenOCD 0.12.0 `ftdi` 驱动 (`T-VIV-07`)**：实测 `MI_00` 绑定 `WinUSB` 下 5 MHz / **30 MHz** Zynq-7020 扫链与 IR/DR 校验全通，并验证 `MI_00 (WinUSB)` 与 `MI_02 (CMSIS-DAP v2)` 同时共存（明确标注禁用 `libusb-win32` 与还原官方 FTDI 驱动步骤）。
  - **产线与单通道回归**：完成 `A7_CH32V305` (`19E80DA`) 生产固件升级复验与 `FT232H` 单通道 (`PID=0x6014`) 枚举/MPSSE 回归。
- **`XLinkStudio` 上位机重命名与「硬件设计参考」内置 Tab** (`tools/XLinkStudio/`):
  - 正式统一命名为 `XLinkStudio`，新增 Tab 3「硬件设计参考（原理图与接线）」，涵盖 CH32V307/305 最小系统、双板型引脚对照、SPI2 双线 SWD `330~470 Ω` 串阻原理及 4 端点 MCU 裁剪边界。

### Fixed & Hardened (v1.7.1 / v1.7.2)
- **CMSIS-DAP 默认时钟与协议合规**：默认上电 SWD 时钟设为 `1 MHz`（与 ARM DAPLink 一致），新增 `DAP_TransferAbort (0x07)` ISR 实时抢占、中低速挡位 ACK/TA 限速与 `>= 36 MHz` 路径 1-nop $t_{ov}$ 采样裕量。
- **三路满载并发加固与 CherryUSB USBHS 修复**：同步修复 CH32 USBHS `INT_ST`/`RX_LEN` 快照、`TOG_OK==0` 重试与 `usbd_ep_is_stalled()` 位掩码问题；扩大 UART RX/TX DMA 缓冲至 `8 KB / 4 KB` 并提升 `USART2 RX` 为 `DMA1` 唯一 `VeryHigh` 优先级；补齐 `dap_transport_poll()` 传输层自愈与关中断热路径有界超时。

## [v1.7.0] - 2026-12-20

### Added & Optimized
- **原生三层 CMSIS-DAP v2.1 (`MI_02` WinUSB, `EP5 0x85/0x05`) 与硬件 `SPI2` 双线加速** (`App/User/dap/`, `App/User/board_cfg.h`):
  - 完成 `dap_transport_usb.c`（8 深度 USB HS 非阻塞环形队列 + 单轮最多 4 包排空）、`dap_core.c`（平台无关 CMSIS-DAP v2.1 协议栈）与 `dap_phy_ch32v30x.c`（CH32V30x 物理层）三层解耦；全部编译开关集中在 `App/User/board_cfg.h`（`SWD_SPI_DUAL_WIRE`、`DAP_PACKET_COUNT=8`、`SWD_SPI_BURST_FAST=1`）。
  - **微架构调优突破 2.0 MB/s+**：高频 32-bit 突发采用直写 `PFIC->IRER/IENR` 轻量屏蔽（消除 `NVIC_DisableIRQ` 内联 `fence.i` 引起的 I-Cache 冲刷）、全内联热路径与寄存器常驻 `GPIOB->CFGHR` 掩码、7 指令内联 `swd_parity32`、`DAP_TransferBlock` 读/写软件流水线（在 8-bit `Req` 移位窗内重叠写回/字节组装与奇偶计算），以及 `DAP_SWJ_Sequence` 硬件 `SPI2` 加速。
  - **实测性能（PMODMaster `XL1549C1W` -> Cortex-M4）**：标称 `144 MHz / 36 MHz SWCLK` 下 OpenOCD 64 KB Flash 读达 **1,545.0 KiB/s**（+23.4%），异步 Overlapped WinUSB 实测 **读 `1.88 MB/s` / 写 `2.03 MB/s`**；`OC_TEST_MHZ=168 / 42 MHz` 下达 **读 `2.24 MB/s` / 写 `2.16 MB/s`**；真实外部 30 MHz JTAG (`SPI1+DMA1`) + 1 Mbps UART + 36 MHz SPI2-SWD 三路并发 0 误码通过。

### Fixed (DeepSeek V4.1 Flash + GPT Low 双模型独立审计闭环)
- **`App/User/dap/dap_phy_ch32v30x.c`**:
  - 四个 SPI2 入口（`dap_phy_swj_sequence`、`dap_phy_swd_transfer`、`read_block`、`write_block`）补齐 `s_connected` 状态保护与 `SWD_SPI_BURST_FAST=0` 条件编译保护，防止未连接或 USB Reset/Disconnect 后访问已禁用的 `SPI2`。
  - `dap_phy_swd_read_block()` 改为发送下一请求前先校验上一字 parity（校验失败不再触发额外 AP/DP 访问），并增加 `count == 0` 入口快速返回。
- **`App/User/dap/dap_transport_usb.c`**:
  - 4 包排空循环遇到长阻塞命令（`0x09 Delay` / `0x10 SWJ_Pins` / `0x7E QueueCommands` / `0x7F ExecuteCommands`）后立即让出主循环，防止连续等待叠加逼近 12.8 s IWDG。
  - 新增 `s_session_gen` 会话代际校验并在 `dap_transport_init()` 中保留未执行的 `s_reset_pending`，消除 USB Reset 后快速重枚举的跨会话竞态。

### Updated
- 同步更新 `README.md`、`docs/DESIGN.md`（第 9 节）与 `docs/TEST_REPORT.md`（第 14–15 节）。

## [v1.5.0] - 2026-12-19

### Added
- **Bootloader V2.1.0 免驱 WinUSB 切换 (`4348:55E1`)** (`Bootloader/`):
  - 变更 USB PID 为 `0x55E1`（彻底避开旧 `0x55E0` 的 CH375 驱动绑定），新增 MS OS 1.0 WCID 描述符（`0xEE` `"MSFT100"`、`CompatID = "WINUSB"`、自定义 `DeviceInterfaceGUID`），Windows 10/11 插入即自动免驱加载系统 `WINUSB.SYS`。
- **全新 C# WPF 高分屏上位机 `FTLinkStudio`** (`tools/FTLinkStudio/`):
  - 替代旧版 Tkinter 脚本（已移除 `tools/ftlink_upgrader.py`），支持 Windows `PerMonitorV2` High-DPI。
  - **内置原生 C# WinUSB IAP 源码**（`WinUsbIap.cs` + `HexParser.cs` + `D2xxNative.cs`），完全去除外部 `WCHIAPToolCLI.exe` 与 CH375 驱动依赖，同时支持图形界面与 `--list`/`--info`/`--bl-info`/`--flash` 无头 CLI 模式。
  - **内置引脚与编译配置生成器**（`CodeGenerator.cs`）：可视化配置 LED、Bootloader 按键、12 路 MPSSE GPIO、CMake 选项，实时检测引脚冲突并一键生成 `App/User/board_cfg.h` 与 `App/build_options.cmake`。
- **完整 12 路 FT2232H Channel A 扩展 MPSSE GPIO 支持** (`App/User/board_cfg.h`, `ftdi_mpsse.c`):
  - 为 `ADBUS4~7` (`0x80`/`0x81`) 与 `ACBUS0~7` (`0x82`/`0x83`) 全部 12 路引脚建立独立宏配置（端口、引脚、推挽/开漏、输入上拉/下拉/浮空），未启用引脚自动保持影子寄存器与 Vivado 兼容掩码。
- **CMSIS-DAP SWD-on-SPI2 硬件加速引脚预留** (`App/User/board_cfg.h`): 预留 `SPI2`（`PB13=SWCLK`, `PB15=SWDIO`, `PB14=SWDIO_IN`, `PB12=SWD_nRST`），与 SPI1 JTAG (`PA4~7`) 及 USART2 (`PA2~3`) 完全零冲突。

### Updated
- 全面更新仓库根目录 `../readme.md`、`FTDI_Sim_Workspace/README.md`、`docs/DESIGN.md` 与 `docs/TEST_REPORT.md`。

## [v1.4.0] - 2026-12-19

### Added
- **Bootloader V2.0 双重防变砖加固与版本元数据** (`Bootloader/`):
  - **装甲 A (12.8 s IWDG)**：跳入 App 前开启独立看门狗，App 主循环持续喂狗，坏固件死锁自动复位回退。
  - **装甲 B (BKP 双重护卫)**：`BKP_DR2` 跟踪 `DIRTY (0xD1A7)` / `TRIAL (0x7A1A)` 一次性试启动，`BKP_DR1` 实现 3 次连续启动未确认自动滞留 Bootloader；App 稳定运行 500 ms 后自动清零确认。
  - 修复 `CMD_IAP_ERASE` 状态机重置、`CMD_IAP_PROM`/`VERIFY` 256 KB 上界越界检查，移除遗留 `CalAddr` Flash 擦写，新增 `CMD_IAP_INFO (0x85)` 与固定地址 `0x08004FC0` 的 `bl_info_t` 元数据，增加 2 Hz 对称 LED 闪烁。
- **独立免驱固件升级上位机** (`tools/ftlink_upgrader.py`):
  - 支持 `--list`、`--info`、`--trigger-only`、`--flash <hex|bin>` 与 `--gui`（Tkinter 图形界面）。
  - 通过 FTDI 原生 D2XX 发送带内魔术指令 `0xF0` 实现免换驱动版本查询与 Bootloader 软触发，支持 `WCHIAPToolCLI.exe` 及内置 `CH375DLL64` 原生刷写回退，并在刷写前拦截低于 `0x5000` 的非法镜像防止破坏 Bootloader。
- **硬件 UID 派生唯一序列号 (`FTDI_UID_SERIAL=ON`)** (`App/User/usbd_ftdi/ftdi_eeprom.c`, `usbd_ftdi.c`): 读取 CH32 96-bit `ESIG_UNIID` 动态生成唯一 USB 字符串序列号（`FT<6HEX>`）与 RAM 副本 FTDI EEPROM 序列号（自动重算 CRC16），彻底解决多台下载器同插 Windows 时的枚举冲突。
- **语义化 LED 状态机与板级引脚宏化** (`App/User/board_cfg.h`, `led_status.c`): 集中宏定义 LED/按键/nRST/VREF 引脚；App 支持未枚举 1 Hz 慢闪、就绪常亮、JTAG 活动 40 ms 快闪、异常快速双闪；Bootloader 为 2 Hz 对称闪烁。
- **Bootloader 物理按键与目标板 `nRST`/`VREF_DET` 编译选项** (`App/build_options.cmake`, `Bootloader/build_options.cmake`, `ftdi_mpsse.c`): 新增 `BOOTLOADER_BTN_ENABLE`（默认 `OFF`）、`TARGET_NRST_ENABLE`（默认 `OFF`，映射 `ADBUS4`）、`TARGET_VREF_ENABLE`（默认 `OFF`，映射 `ADBUS7`）。

## [v1.3.0] - 2026-12-19

### Added
- **复合扩展接口编译选项 `FTDI_EXTRA_INTF=NONE|HID|WINUSB`** (`App/CMakeLists.txt`, `App/User/usbd_ftdi/usbd_ftdi.c`):
  - `HID`：在 FT2232H `MI_02` 追加 64 B Vendor-Defined HID（`EP5 0x85/0x05`，CMSIS-DAP v1 传输就绪），Windows 10 免驱枚举。
  - `WINUSB`：在 FT2232H `MI_02` 追加 Bulk 端点（`EP5 0x85/0x05`，HS 512 B / FS 64 B）及 MS OS 2.0 BOS/Descriptor Set（自动绑定 `WINUSB` 与 CMSIS-DAP v2 GUID），Windows 10 免驱三接口共存实测通过。
  - 为 `HID` / `WINUSB` 模式分配独立 USB 序列号后缀（`20260405H1` / `20260405W1`），避免切换模式时与 Windows `MI_02` 注册表缓存冲突。
- **强制 USB Full-Speed 编译选项 `FTDI_FORCE_USB_FS=ON|OFF`** (`App/CMakeLists.txt`, `usb_dc_usbhs.c`): 支持强制将 USBHS PHY 锁定在 12 Mbps Full-Speed (64 B MPS) 并通过全套 MPSSE / JTAG / UART 实测。
- **构建说明与验证脚本**：新增 `README.md`（完整编译选项表）与 `tests/test_winusb_echo.py`。

### Fixed
- **低速 TCK / 超长 `0x8F` 循环内的 Latency Timer 与 EP0 中止响应** (`App/User/usbd_ftdi/ftdi_mpsse.c`, `usbd_ftdi.c`): 在低速位翻转（`jtag_delay_value >= 16`）与 `0x8F` 长时钟循环内周期性推进 `soft_timer_task()`、`ftdi_timer_handle()` 与 `cdc_uart_poll(0)`，并在检测到 `ftdi_jtag_ctrl_pending()`（`SIO_RESET`/`PURGE_TX`/`SET_BITMODE`）时立即中止当前长包返回主循环执行。

## [v1.2.1] - 2026-12-19

### Fixed & Optimized (Audit Closeout)
- **P0 — EP0 控制请求主循环延迟执行** (`App/User/usbd_ftdi/usbd_ftdi.c`, `App/User/main.c`): 新增 `ftdi_poll_pending_ctrl()`，将 `SIO_RESET`、`SIO_SET_BITMODE`、`SIO_SET_BAUDRATE`、`SIO_SET_DATA` 从 USB EP0 ISR 移至主循环统一执行，彻底消除与在途 `mpsse_execute()` / SPI1 DMA / USART2 DMA 的并发竞态。
- **P1 — JTAG OUT Ping-Pong 2×512 B 双缓冲提速** (`App/User/usbd_ftdi/usbd_ftdi.c`): 升级 `jtag_req_buf[2][512]`，接收回调立即向另一块空闲缓冲发起下一笔 OUT 接收，实现 USB 与 SPI1 DMA 流水线重叠；HelloFPGA-7020 4.05 MB `.bit` 烧录耗时由 1,268 ms 降至 **1,101 ms (~29.40 Mbps，12.9× vs Bit-Bang)**。
- **P1 — 串口溢出告警与长 `0x8F` 间隙轮询** (`App/User/usbd_ftdi/cdc_uart.c`, `ftdi_mpsse.c`): 新增 `uart_out_armed` 自动重试、`cdc_uart_purge()` 同步释放暂停的 OUT 端点、2 KB 环形缓冲高水位反压软件 `OE (0x02)` 告警，以及 `0x8F` 长时钟循环内每 32 bit 轮询一次 `cdc_uart_poll(0)`。
- **P1/P2 — Bootloader 与参数钳位加固** (`Bootloader/User/main.c`, `App/User/usbd_ftdi/usbd_ftdi.c`): `Bootloader` 按键/`End_Flag` 跳转前统一校验 `is_app_valid()`，`IAP_2_APP()` 改为先关 `USBHS`/`USBFS` NVIC 并清 pending 再关外设时钟；`SIO_SET_LATENCY_TIMER` 钳位最小值 `1 ms`。

## [v1.2.0] - 2026-12-19

### Added
- **36 MHz SPI1 DMA 硬件加速挡位** (`App/User/usbd_ftdi/ftdi_mpsse.c`): 放开 `144 MHz / 4 = 36 MHz` SPI1 分频，支持单条最高 64 KB MPSSE 移位指令跨 512 B USB OUT 包零拷贝流式进入 DMA1_Ch3/Ch2，HelloFPGA-7020 (4.05 MB `.bit`) 烧录耗时降至 **1.268 s (~25.52 Mbps，较 Bit-Bang 提速 11.2×)**。
- **Channel B 串口硬件错误检测与 FTDI Line Status 上报** (`App/User/usbd_ftdi/cdc_uart.c`): 在 `cdc_uart_poll()` 中监测 `USART2->STATR` (`ORE/PE/FE/NE`)，并按 FTDI 协议映射至 2 字节状态头 (`0x02/0x04/0x08`) 上报主机驱动。
- **USB Full-Speed (12 Mbps) 完整双速回退** (`App/User/usbd_ftdi/usbd_ftdi.c`): 补齐 FS/HS 配置描述符、Device Qualifier 与 Other Speed Configuration 描述符，支持运行时按 `g_usb_mps` (512/64) 动态封包。
- **Latency Timer (`0x09`/`0x0A`) 与 `0x87` Send Immediate 完整适配** (`App/User/usbd_ftdi/usbd_ftdi.c`): 支持 1~255 ms 动态延迟定时器与即时刷新。
- **可选超频测试桩 (`#ifdef OC_TEST_MHZ`)** (`App/User/system_ch32v30x.c`): 支持 168 / 192 / 216 MHz PLL2 超频频率扫描（默认未定义，零影响）。
- **自动化验证测试套件与文档**:
  - 新增 `docs/DESIGN.md`、`docs/TEST_REPORT.md`、`CHANGELOG.md`。
  - 新增 `tests/vivado_36m_test.tcl`、`tests/vivado_ila_vio_test.tcl`、`tests/xsdb_ps_test.tcl`、`tests/run_oc_sweep.ps1`、`tests/test_usb_mpsse_suite.py`、`tests/test_jtag_bypass_spi.py`、`tests/test_uart_6m_10min.py`。
  - 自建 Zynq-7020 PL 验证工程 `bench/zynq_ila_vio`（含 VIO + ILA）。

### Changed
- **历史工程归档整理**: 将仓库原有杂项固件工程目录 `1_Fw/` (4.19 GB) 整体移入 `_legacy_archive/1_Fw/` 并在 `.gitignore` 中排除，同步忽略编译产物与 Vivado 临时日志。
- **GPIO 状态回读 (`0x81`/`0x83`) 真实化**: 移除旧版硬编码魔数返回值，改为维护真实引脚方向/电平状态并与 SPI1 引脚复用动态切换解耦。

### Verified
- Vivado 2018.3 & Vivado 2023.1.1：器件扫描、Bitstream 烧录 (`DONE=1, CRC_ERR=0`)、VIO 多向量写读、ILA 1024 采样点捕获全部通过。
- XSDB / ARM DAP：Zynq-7020 PS Cortex-A9 识别与 OCM 读写校验通过。
- 频率上限扫描：确认 HelloFPGA-7020 杜邦线无误码上限为 **36 MHz**（42/48/54/72 MHz 实测均在目标 JTAG 时序阶段失效）。
- 串口压测：9600 bps ~ 6 Mbps 扫频 0 误码；6 Mbps 10 分钟 (600.02 s) 持续打流双向收发 **357.29 MB**（87,229 chunks，有效速率 **5.95 Mbps**），**0 误码、0 超时**（见 `docs/TEST_REPORT.md`）。
