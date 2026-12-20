# CH32V30x FT2232H / FT232H 高速 USB-JTAG、UART & CMSIS-DAP v2 仿真器 (`XLink`)

基于 **WCH CH32V305 / CH32V307** 内置 USB 2.0 High-Speed (480 Mbps) PHY 与 CherryUSB 实现的单芯片三合一高速调试仿真方案，免外部 FTDI 芯片，直接兼容官方 Windows/Linux FTDI D2XX/VCP 驱动、**Xilinx Vivado (2018.3 / 2023.1)**、**Vitis/XSDB**、**OpenOCD**、**pyOCD** 及 **Keil / IAR / probe-rs**。

> **当前主线工程目录**：[`FTDI_Sim_Workspace/`](./FTDI_Sim_Workspace/)（当前版本 **v1.8.0**）

## 核心特性

- **Channel A (`MI_00`) — 36 MHz 硬件 SPI1+DMA JTAG MPSSE**：
  - 支持超长 64 KB MPSSE 指令跨 512 B USB OUT 包零拷贝流式进入 SPI1 DMA + 2×512 B Ping-Pong 双缓冲。
  - 在 `HelloFPGA-7020` (`xc7z020clg484-2`) 实测 4.05 MB `.bit` 烧录最快 **1.101 s (~29.40 Mbps)**，较纯 GPIO Bit-Bang 提速 **12.9×**；Vivado ILA / VIO / XSDB ARM DAP、QSPI Flash 烧录启动及 **OpenOCD 0.12.0 `ftdi` 30 MHz** 全通过。
  - 完整支持 FT2232H Channel A 全部 **12 路扩展 MPSSE GPIO (`ADBUS4~7` + `ACBUS0~7`)** 独立宏定义配置（含目标板 `nRST` / `VREF_DET` 映射）。
- **Channel B (`MI_01`) — 6 Mbps 双向 DMA 高速串口**：
  - USART2 双向 DMA（8 KB RX 环形 + 4 KB TX）+ 硬件错误 (`ORE/PE/FE/NE`) FTDI Line Status 上报，实测 **6 Mbps 连续 10 分钟（357.29 MB）0 误码**。
- **Channel C (`MI_02`) — 原生免驱 CMSIS-DAP v2.1 (`SPI2` 双线硬件加速)**：
  - 支持通过 `FTDI_EXTRA_INTF=WINUSB|HID` 追加 `MI_02`（Windows 10/11 MS OS 2.0 免驱），与 FTDI 双通道零冲突共存；同步支持 USB Full-Speed (12 Mbps) 动态回退。
  - 硬件双线加速（`PB13=SWCLK`、`PB15=SWDIO` 经 `330~470 Ω` 串阻接目标 `SWDIO`、`PB14=SWDIO_IN`、`PB12=SWD_nRST`）+ 8 深度 USB HS 非阻塞流水线 + 无 `fence.i` 突发优化：标称 `144 MHz / 36 MHz SWCLK` 异步 Overlapped WinUSB 实测 **读 `1.88 MB/s` / 写 `2.03 MB/s`**（`168 MHz / 42 MHz` 达 **读 `2.24 MB/s` / 写 `2.16 MB/s`**），支持与 30 MHz JTAG 和 1 Mbps UART **三路满载并发零误码**。
- **Bootloader V2.1.0 免驱 WinUSB IAP + 双重防变砖护卫**：
  - 采用 PID **`4348:55E1`** + MS OS 1.0 WCID 自动绑定 Windows 原生 `WINUSB.SYS`（彻底告别 CH375 驱动与旧版 `WCHIAPToolCLI.exe`）。
  - 内置 12.8 s IWDG 看门狗（装甲 A）与 `BKP_DR1/DR2` 一次性试启动 + 3 次崩溃自动回退（装甲 B），刷写中断或坏固件永不变砖；基于 CH32 96-bit 硬件 UID 自动派生唯一 USB/EEPROM 序列号，多台同插零冲突。
- **C# 高分屏上位机 `XLinkStudio` (`FTDI_Sim_Workspace/tools/XLinkStudio/`)**：
  - `.NET 9` WPF + `PerMonitorV2` High-DPI，内置原生 C# WinUSB IAP 源码，集成 **Tab 1 固件升级与诊断**（D2XX 软触发 + 无头 CLI）、**Tab 2 引脚与编译配置生成器**（自动冲突检测生成 `board_cfg.h`/`build_options.cmake`）以及 **Tab 3 硬件设计参考（原理图与接线指南）**。

## 实测性能与跨芯片验证摘要

详细原始数据与一键复现脚本见 [`FTDI_Sim_Workspace/docs/TEST_REPORT.md`](./FTDI_Sim_Workspace/docs/TEST_REPORT.md)：

| 测试维度 | 实测对象 | 核心实测结果 |
|---|---|---|
| **Xilinx FPGA JTAG** | Zynq-7020 / Artix-7 (`XC7A35T`) | 36 MHz SPI1 DMA，4.05 MB `.bit` **1.101 s (~29.40 Mbps)**；ILA / VIO / QSPI Flash Boot / OpenOCD 30 MHz 全通 |
| **高速串口并发** | USART2 (`PA2 <-> PA3`) | **6 Mbps 10 分钟（357.29 MB）0 误码**；30 MHz JTAG + 1 Mbps UART + 36 MHz SWD 三路并发 0 误码 |
| **ARM SWD 极限** | **RP2040 / GD32F350 / STM32G031** | 稳定 SWCLK 上限：**RP2040 `48 MHz`** > **GD32F350 `42 MHz`** > **STM32G031 `36 MHz`**；吞吐突破 **2.03 MB/s** (`144 MHz`) |
| **RISC-V + FPGA SWD** | **AG32VF303** (对比商业 DAPLink) | 固件内建写后 `idle >= 2` 开箱直连（商业 `Air32 MINI DAPLink` 默认失败）；200 MHz PLL 下稳跑 **`9.0 MHz`**（SRAM 写 **447.6 KiB/s, +9.6×**，Flash 擦写全通） |

## Windows 驱动使用与切换说明

- **Vivado `hw_server` / Vitis / `XLinkStudio`**：保持 `MI_00` 为官方 FTDI 驱动（`ftdibus.sys`，Windows 默认免驱），`MI_02` 为系统免驱 WinUSB。
- **OpenOCD (`adapter driver ftdi`)**：需用 Zadig 将 `MI_00` 切换为 **`WinUSB`**，此时 `MI_00` (OpenOCD 30 MHz JTAG) 与 `MI_02` (CMSIS-DAP v2) **可同时在线共存**。
- **严禁将 `MI_00` 设为 `libusb-win32`**：不仅 `MI_00` 会报 `LIBUSB_ERROR_ACCESS`，还会连带阻塞同设备 `MI_02` 的 `libusb-1.0` 访问。
- **切回官方 FTDI 驱动**：设备管理器 → 通用串行总线设备 → 右键 `XLink JTAG` (`MI_00`) → 更新驱动程序 → 浏览我的电脑 → 让我从可用驱动程序列表中选取 → 选择 `USB Serial Converter A`（FTDI）即可一键还原。

## 硬件兼容性

实测平台：
- `PMODMaster_CH32V30x_20260405` (`CH32V307RCT6`) + `HelloFPGA-7020` (`xc7z020clg484-2`)
- 板载 CH32V305 平台：[alwaysmy/Artix-7_GTP_USB3_WCH_MCU](https://github.com/alwaysmy/Artix-7_GTP_USB3_WCH_MCU)

![Hardware Reference](./readme_att/image-20251008003302689.png)

## 快速开始

```powershell
# 1. 构建 App 固件（默认 FT2232H, USB HS, 144 MHz, SPI1+DMA, UID 序列号）
cd FTDI_Sim_Workspace
cmake -S App -B App/build -G Ninja
cmake --build App/build -j 8

# 2. 构建并启动 C# 上位机 XLinkStudio（内置「硬件设计参考」Tab）
dotnet build tools/XLinkStudio/XLinkStudio.csproj -c Release
.\tools\XLinkStudio\bin\Release\net9.0-windows\XLinkStudio.exe
```

## 文档导航

- 构建与全部编译选项说明：[`FTDI_Sim_Workspace/README.md`](./FTDI_Sim_Workspace/README.md)
- 架构与协议设计文档：[`FTDI_Sim_Workspace/docs/DESIGN.md`](./FTDI_Sim_Workspace/docs/DESIGN.md)
- 测试计划与验收矩阵：[`FTDI_Sim_Workspace/docs/TEST_PLAN.md`](./FTDI_Sim_Workspace/docs/TEST_PLAN.md)
- 硬件实测与性能基准报告：[`FTDI_Sim_Workspace/docs/TEST_REPORT.md`](./FTDI_Sim_Workspace/docs/TEST_REPORT.md)
- 版本更新日志：[`FTDI_Sim_Workspace/CHANGELOG.md`](./FTDI_Sim_Workspace/CHANGELOG.md)

## 许可证 (License)

本项目采用 **MIT + NO CLAUDE License (`MITNC-1.0` / `LicenseRef-MITNC-1.0`)**，详见 [`LICENSE`](./LICENSE)。