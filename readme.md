# CH32V30x FT2232H / FT232H 高速 USB-JTAG & UART 仿真器

基于 **WCH CH32V305 / CH32V307** 内置 USB 2.0 High-Speed (480 Mbps) PHY 与 CherryUSB 实现的免外部 FTDI 芯片仿真方案，直接兼容官方 Windows/Linux FTDI D2XX/VCP 驱动、**Xilinx Vivado (2018.3 / 2023.1)**、**Vitis/XSDB** 及 **OpenOCD**。

> **当前主线工程目录**：[`FTDI_Sim_Workspace/`](./FTDI_Sim_Workspace/)（当前版本 **v1.7.0**）

## 核心特性

- **Channel A (`MI_00`) — 36 MHz 硬件 SPI1+DMA JTAG MPSSE**：
  - 支持超长 64 KB MPSSE 指令跨 512 B USB OUT 包零拷贝流式进入 SPI1 DMA + 2×512 B Ping-Pong 双缓冲。
  - 在 `HelloFPGA-7020` (`xc7z020clg484-2`) 实测 4.05 MB `.bit` 烧录最快 **1.101 s (~29.40 Mbps)**，较纯 GPIO Bit-Bang 提速 **12.9×**；Vivado ILA / VIO / XSDB ARM DAP 全通过。
  - 完整支持 FT2232H Channel A 全部 **12 路扩展 MPSSE GPIO (`ADBUS4~7` + `ACBUS0~7`)** 独立宏定义配置（含目标板 `nRST` / `VREF_DET` 映射）。
- **Channel B (`MI_01`) — 6 Mbps 双向 DMA 高速串口**：
  - USART2 双向 DMA + 硬件错误 (`ORE/PE/FE/NE`) FTDI Line Status 上报，实测 **6 Mbps 连续 10 分钟（357.29 MB）0 误码**。
- **USB 双速回退 & 复合扩展接口 (`MI_02`)**：
  - 完整支持 USB High-Speed (480 Mbps, 512 B MPS) 与 Full-Speed (12 Mbps, 64 B MPS) 动态回退。
  - 支持通过 `FTDI_EXTRA_INTF=HID|WINUSB` 在 `MI_02` 追加免驱自定义 HID (CMSIS-DAP v1) 或 WinUSB (MS OS 2.0 / CMSIS-DAP v2) 接口，与 FTDI 双通道零冲突共存。
  - **原生三层 CMSIS-DAP v2.1 (`SPI2` 双线硬件加速 + 8 深度 USB HS 流水线)**：`PB13=SWCLK`、`PB15=SWDIO`（经 330~470 Ω 串阻接目标 `SWDIO`）、`PB14=SWDIO_IN`、`PB12=SWD_nRST`；标称 `144 MHz / 36 MHz SWCLK` 异步 Overlapped WinUSB 实测 **读 `1.88 MB/s` / 写 `2.03 MB/s`**（`168 MHz / 42 MHz` 下达 **读 `2.24 MB/s` / 写 `2.16 MB/s`**），支持与 30 MHz JTAG 和 1 Mbps UART 三路并发零误码。
- **Bootloader V2.1.0 免驱 WinUSB IAP + 双重防变砖护卫**：
  - 采用全新 PID **`4348:55E1`** 与 MS OS 1.0 WCID 自动绑定 Windows 原生 `WINUSB.SYS`（彻底告别 CH375 驱动与旧版 `WCHIAPToolCLI.exe`）。
  - 内置 12.8 s IWDG 看门狗（装甲 A）与 `BKP_DR1/DR2` 一次性试启动 + 3 次崩溃自动回退（装甲 B），刷写中断或坏固件永不变砖。
  - 支持基于 CH32 96-bit 硬件 UID 自动派生唯一 USB/EEPROM 序列号（自动重算 CRC16），多台同插 Windows 零冲突。
- **C# 高分屏上位机 `FTLinkStudio` (`FTDI_Sim_Workspace/tools/FTLinkStudio/`)**：
  - `.NET 9` WPF + `PerMonitorV2` High-DPI，内置原生 C# WinUSB IAP 源码，支持一键 D2XX 软触发升级、版本诊断、无头 CLI，以及可视化 **12 路引脚与 CMake 编译配置生成器**（自动检测引脚冲突并生成 `board_cfg.h` / `build_options.cmake`）。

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

# 2. 构建并启动 C# 上位机 FTLinkStudio
dotnet build tools/FTLinkStudio/FTLinkStudio.csproj -c Release
.\tools\FTLinkStudio\bin\Release\net9.0-windows\FTLinkStudio.exe
```

## 文档导航

- 构建与全部编译选项说明：[`FTDI_Sim_Workspace/README.md`](./FTDI_Sim_Workspace/README.md)
- 架构与协议设计文档：[`FTDI_Sim_Workspace/docs/DESIGN.md`](./FTDI_Sim_Workspace/docs/DESIGN.md)
- 硬件实测与性能基准报告：[`FTDI_Sim_Workspace/docs/TEST_REPORT.md`](./FTDI_Sim_Workspace/docs/TEST_REPORT.md)
- 版本更新日志：[`FTDI_Sim_Workspace/CHANGELOG.md`](./FTDI_Sim_Workspace/CHANGELOG.md)