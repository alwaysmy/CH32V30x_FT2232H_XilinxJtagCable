# CH32V30x FT2232H / FT232H USB-JTAG、UART & CMSIS-DAP v2 仿真器 (`XLink` / `FTDI_Sim_Workspace`)

基于 CH32V305 / CH32V307 内部 USBHS PHY 与 CherryUSB 实现的高速三合一调试仿真固件（FT2232H + CMSIS-DAP v2.1 复合设备）：
- **Channel A (`MI_00`)**：Xilinx / Digilent 兼容 JTAG MPSSE，硬件 SPI1+DMA 加速最高 **36 MHz TCK**（4.05 MB Zynq-7020 `.bit` 烧录实测最快 **0.99 s / 32.59 Mbps**）。
- **Channel B (`MI_01`)**：USART2 双向 DMA 串口，实测 **6 Mbps 连续 10 分钟（357.29 MB）0 误码**。
- **Channel C (`MI_02`)**：Windows 10/11 免驱 **WinUSB (MS OS 2.0) 原生 CMSIS-DAP v2.1**，采用 **SPI2 双线硬件加速 + 8 深度 USB HS 流水线 + 无 `fence.i` 软件流水线**，标称 `144 MHz / 36 MHz SWCLK` 异步 Overlapped WinUSB 实测 **读 `1.88 MB/s` / 写 `2.03 MB/s`**（`OC_TEST_MHZ=168 / 42 MHz` 下达 **读 `2.24 MB/s` / 写 `2.16 MB/s`**），支持与 30 MHz JTAG 和 1 Mbps UART **三路并发零误码运行**；亦可选 `HID` (CMSIS-DAP v1) 或关闭。

## 快速构建与烧录

### 环境依赖
- MounRiver Studio 3 RISC-V GCC12 工具链（默认路径已在 `App/CMakeLists.txt` 配置，可在文件中修改 `TOOLCHAIN_FOLDER`）
- CMake >= 3.16 + Ninja（或 MinGW Make）
- WCH OpenOCD（随 MRS3 附带）与 WCH-LinkE

### 默认构建（FT2232H，USB High-Speed，144 MHz，无附加 `MI_02`）

```powershell
cd FTDI_Sim_Workspace
cmake -S App -B App/build -G Ninja
cmake --build App/build -j 8
```

### 烧录（App + Bootloader）

```powershell
& "C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH\OpenOCD\OpenOCD\bin\openocd.exe" `
  -f "C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH\OpenOCD\OpenOCD\bin\wch-riscv.cfg" `
  -f tests/flash_all.tcl
```

## 编译选项说明

所有编译选项已集中定义在 **`App/build_options.cmake`** 中（打开文件即可一目了然看到所有开关和默认值），并且**全部支持通过 `cmake -D<选项>=<值>` 命令行覆盖**。

| 选项名 | 定义文件 | 可选值 | 默认值 | 说明 |
|---|---|---|---|---|
| `FTDI_DEV` | `App/build_options.cmake` | `FT2232H` / `FT232H` | `FT2232H` | 切换双通道 FT2232H（`PID_6010`）或单通道 FT232H（`PID_6014`） |
| `FTDI_EXTRA_INTF` | `App/build_options.cmake` | `NONE` / `HID` / `WINUSB` | `NONE` | 在 `MI_00`/`MI_01` 后追加 `MI_02`（`EP5 0x85/0x05`）：`HID`（64 B Vendor HID, CMSIS-DAP v1, SN `20260405H1`）；`WINUSB`（Bulk + MS OS 2.0 BOS + CMSIS-DAP v2 GUID `{CDB3B5AD-293B-4663-AA36-1AAE46463776}`, SN `20260405W1`），Windows 10 免驱 |
| `FTDI_FORCE_USB_FS` | `App/build_options.cmake` | `OFF` / `ON` | `OFF` | 强制 USBHS PHY 工作在 **Full-Speed (12 Mbps, 64 B MPS)** 模式，用于回退兼容或 GD32 全速基线对比 |
| `USE_HWSPI` | `App/build_options.cmake` | `ON` / `OFF` | `ON` | `ON` 启用 SPI1+DMA 硬件 JTAG 加速（最高 36 MHz）；`OFF` 退回纯 GPIO Bit-Bang |
| `OC_TEST_MHZ` | `App/build_options.cmake` | `0` / `168` / `192` / `216` | `0` | 可选 PLL2 超频测试挡位（`0` 为默认 144 MHz 生产主频） |
| `DEBUGPRINT_ENABLE` | `App/build_options.cmake` | `OFF` / `ON` | `OFF` | `ON` 开启 USART3 (`PB10`) 调试日志输出；生产保持 `OFF` |
| `FTDI_UID_SERIAL` | `App/build_options.cmake` | `ON` / `OFF` | `ON` | 基于 CH32 96-bit 硬件 UID 自动派生唯一 USB & EEPROM 序列号（自动重算 CRC16），多台同插零冲突 |
| `BOOTLOADER_BTN_ENABLE` | `App/build_options.cmake` & `Bootloader/build_options.cmake` | `OFF` / `ON` | `OFF` | 是否启用物理 Bootloader 触发按键（默认 `PA8`，生产默认关闭，推荐使用免驱上位机软触发） |
| `TARGET_NRST_ENABLE` | `App/build_options.cmake` | `OFF` / `ON` | `OFF` | 启用目标板硬件复位输出 `nRST`（默认 `PB0`，映射至 MPSSE `ADBUS4`，可在 `App/User/board_cfg.h` 修改引脚） |
| `TARGET_VREF_ENABLE` | `App/build_options.cmake` | `OFF` / `ON` | `OFF` | 启用目标板供电状态监测 `VREF_DET`（默认 `PB1`，映射至 MPSSE `ADBUS7`，可在 `App/User/board_cfg.h` 修改引脚） |
| `SWD_SPI_DUAL_WIRE` | `App/User/board_cfg.h` / CMake `-D` | `0` / `1` | `1`（或 `board_cfg.h` 配置） | `1` 启用 `SPI2` 双线硬件 SWD 加速（`PB15 --[330~470Ω]--> SWDIO <-- PB14` + `PB13=SCK`）；`0` 退回单线 `PB14` GPIO Bit-Bang |
| `DAP_PACKET_COUNT` | `App/User/board_cfg.h` / CMake `-D` | 2 的幂（`1..8`） | `8` | CMSIS-DAP v2 USB HS 非阻塞 RX/TX 流水队列深度（`8 × 512 B` 双向共 `8 KB` SRAM） |
| `SWD_SPI_BURST_FAST` | `App/User/board_cfg.h` / CMake `-D` | `0` / `1` | `1` | `>= 9 MHz` 开启无 `fence.i` 2 字节无缝 32-bit `SPI2` 突发与 `TransferBlock` 软件流水线（标称 144 MHz 突破 **2.0 MB/s**） |

### 独立固件升级、引脚配置与硬件参考上位机 (`tools/XLinkStudio/`)

基于 **C# WPF (`net9.0-windows`, PerMonitorV2 High-DPI)** 编写，**内置原生 C# WinUSB IAP 源码**（直接操作 `winusb.dll` + `ftd2xx.dll`，**彻底告别 `WCHIAPToolCLI.exe` 与 CH375 驱动**）：
- **Tab 1 — 固件升级与诊断**：支持官方 D2XX `FT_ReadEE`/`FT_WriteEE` 扩展地址免驱版本查询与 Bootloader 软触发、Bootloader V2.1.1 (`VID=0x4348, PID=0x55E1`, MS OS 1.0 WCID 自动绑定系统 `WINUSB`) 免驱擦写/全片校验/自动重启闭环。
- **Tab 2 — 引脚与编译配置生成器**：可视化配置 LED、Bootloader 按键、FT2232H Channel A 全部 **12 路扩展 MPSSE GPIO (`ADBUS4~7` + `ACBUS0~7`)** 及 `build_options.cmake` 选项，自动检测与 JTAG/UART/USB/SWD 的引脚冲突并一键生成 `App/User/board_cfg.h` 与 `App/build_options.cmake`。
- **Tab 3 — 硬件设计参考（原理图与接线指南）**：完整硬件设计参考（CH32V307/305 最小系统与 USBHS、PMODMaster/A7 引脚对照、SPI2 双线 SWD `330~470 Ω` 串阻原理、4 端点 MCU 裁剪边界）已内置在 GUI 中，**请直接打开 `XLinkStudio.exe` 查看**。

```powershell
# 构建 XLinkStudio (需 .NET 9 SDK)
dotnet build tools/XLinkStudio/XLinkStudio.csproj -c Release

# 启动高分屏图形界面（含「硬件设计参考」Tab）
.\tools\XLinkStudio\bin\Release\net9.0-windows\XLinkStudio.exe

# 无头 CLI 模式（便于脚本自动化）
$exe = ".\tools\XLinkStudio\bin\Release\net9.0-windows\XLinkStudio.exe"
& $exe --list | Out-Host
& $exe --info | Out-Host
& $exe --flash App/build/CH32V30x_JtagCable.hex | Out-Host
```

### 扩展 MPSSE GPIO 与 CMSIS-DAP v2.1 SWD (SPI2 双线加速) 引脚

- **Channel A 12 路扩展 MPSSE GPIO (`ADBUS4~7` via `0x80/0x81`, `ACBUS0~7` via `0x82/0x83`)**：全部通过 `App/User/board_cfg.h` 中的 `MPSSE_ADBUS4..7_*` / `MPSSE_ACBUS0..7_*` 宏独立开关与映射（默认关闭并回退影子寄存器 + Vivado 兼容掩码；可用 `XLinkStudio` 图形化配置）。
- **CMSIS-DAP v2.1 SWD（硬件 SPI2 双线加速，与 SPI1 JTAG `PA4~7` & USART2 `PA2~3` 零冲突）**：
  - `SWCLK` -> `PB13` (`SPI2_SCK`)
  - `SWDIO` -> `PB15` (`SPI2_MOSI`，经 `330 Ω ~ 470 Ω` 串阻接目标 `SWDIO`)
  - `SWDIO_IN` -> `PB14` (`SPI2_MISO`，直连目标 `SWDIO`；`SWD_SPI_DUAL_WIRE=0` 时单线 Bit-Bang 复用此脚)
  - `SWD_nRST` -> `PB12`（开漏目标复位）

**常用 `-D` 覆盖示例**：

```powershell
# 1) 启用 FT2232H + WinUSB (MI_02) 免驱复合设备
cmake -S App -B App/build -DFTDI_EXTRA_INTF=WINUSB -DFTDI_FORCE_USB_FS=OFF
cmake --build App/build -j 8

# 2) 启用 FT2232H + Custom HID (MI_02) 免驱复合设备
cmake -S App -B App/build -DFTDI_EXTRA_INTF=HID -DFTDI_FORCE_USB_FS=OFF
cmake --build App/build -j 8

# 3) 强制 USB Full-Speed (12 Mbps, 64 B MPS) 回退测试
cmake -S App -B App/build -DFTDI_FORCE_USB_FS=ON -DFTDI_EXTRA_INTF=NONE
cmake --build App/build -j 8

# 4) 恢复默认生产构建
cmake -S App -B App/build -DFTDI_DEV=FT2232H -DFTDI_EXTRA_INTF=NONE -DFTDI_FORCE_USB_FS=OFF -DUSE_HWSPI=ON -DOC_TEST_MHZ=0 -DDEBUGPRINT_ENABLE=OFF
cmake --build App/build -j 8
```

## 实测速度对比

详细测试条件、目标芯片与一键复现脚本见 [`docs/TEST_REPORT.md`](./docs/TEST_REPORT.md) 与 [`GD32F350_FT2232H_DAP/README.md`](./GD32F350_FT2232H_DAP/README.md)：

### 1. JTAG / FPGA 与串口速度对比

| 测试项 | 原版 FTDI (FT232H) | CH32V30x (USB-HS) | GD32F350G8 (USB-FS) |
|---|---|---|---|
| **Vivado `.bit` 烧录速度** | `26.12 Mbps` (`1.24 s` / 4.05 MB) | **`32.59 Mbps`** (`0.99 s` / 4.05 MB) | `7.19 Mbps` (`2.32 s` / 2.08 MB) |
| **MPSSE 纯发 (`0x19`)** | `3,242.9 KiB/s` | **`4,101.0 KiB/s`** (+26%) | `930.5 KiB/s` |
| **MPSSE 全双工 (`0x39`)** | `1,463.6 KiB/s` | **`1,580.9 KiB/s`** | `450.0 KiB/s` |
| **Vivado `xsdb` 内存读取** | **`397.4 KiB/s`** | `264.8 KiB/s` | `63.5 KiB/s` |
| **高速串口 (Channel B)** | 理论 `12 Mbps` | **实测 `6 Mbps` 0 误码** | 无物理 UART（4 端点限制） |

### 2. CMSIS-DAP v2 (SWD) 速度与频率上限对比

| 测试项 | CH32V30x (USB-HS, SPI2 双线) | GD32F350G8 (USB-FS, GPIO) |
|---|---|---|
| **WinUSB 原始吞吐（读 / 写）** | **`1.88 / 2.03 MB/s`**（超频达 **`2.24 / 2.16 MB/s`**） | — |
| **OpenOCD 读速** | **`1,545.0 KiB/s`** | `217.6 KiB/s` |
| **pyOCD 写 / 读速** | **`905.3 / 623.2 KiB/s`** | `180.1 / 183.8 KiB/s` |
| **稳定 SWCLK 上限** | **RP2040 `48 MHz`** / **GD32 `42 MHz`** / **STM32 `36 MHz`** / **AG32 `9.0 MHz`** | **STM32 `36 MHz`** |
| **多通道并发** | **JTAG + UART + SWD** 三路并发 0 误码 | **JTAG + SWD** 二路并发 0 误码 |

## Windows 驱动切换与注意事项（Vivado / XLinkStudio vs OpenOCD `ftdi`）

`FT2232H + WINUSB` 复合设备在 Windows 下包含三个接口：`MI_00`（JTAG）、`MI_01`（UART）、`MI_02`（CMSIS-DAP v2 WinUSB）。

| 使用场景 | `MI_00` 推荐驱动 | `MI_02` (CMSIS-DAP v2) 状态 | 说明 |
|---|---|---|---|
| **Vivado `hw_server` / Vitis / `XLinkStudio`** | 官方 FTDI **`ftdibus.sys`**（默认免驱） | 正常可用（WinUSB） | 日常 Xilinx FPGA 开发与固件升级推荐状态 |
| **OpenOCD `adapter driver ftdi`** | **`WinUSB`**（通过 Zadig 替换 `MI_00`） | **可同时在线共存** | 实测 30 MHz JTAG (`MI_00`) 与 `pyocd`/`agrv_openocd` (`MI_02`) 互不干扰 |
| **禁止配置** | **`libusb-win32`（严禁使用）** | **会被连带阻塞** | `MI_00` 会报 `LIBUSB_ERROR_ACCESS`，并阻塞 `libusb-1.0` 枚举同设备的 `MI_02` |

- **如何从 OpenOCD (`WinUSB`) 一键还原回 Vivado/XLinkStudio（官方 FTDI 驱动）**：打开 Windows **设备管理器** → 展开「通用串行总线设备」→ 右键 `XLink JTAG`（对应 `MI_00`）→ **更新驱动程序** → **浏览我的电脑以查找驱动程序** → **让我从计算机上的可用驱动程序列表中选取** → 选择 **`USB Serial Converter A`**（FTDI）即可恢复，无需卸载重装。
- Linux 下无此互斥限制，可直接按 udev 规则使用 OpenOCD `ftdi` 与 CMSIS-DAP v2。

## 相关文档与测试套件

- 架构与协议设计：`docs/DESIGN.md`
- 测试用例计划：`docs/TEST_PLAN.md`
- 硬件实测与性能基准报告：`docs/TEST_REPORT.md`
- USB 1.1 Full-Speed MPSSE 吞吐分析：`docs/USB_FS_MPSSE_THROUGHPUT_ANALYSIS.md`
- 版本变更记录：`CHANGELOG.md`
- **GD32F350G8 低成本二合一衍生版 (`GD32F350_FT2232H_DAP/`)**：`GD32F350_FT2232H_DAP/README.md`、`GD32F350_FT2232H_DAP/docs/DESIGN.md`、`GD32F350_FT2232H_DAP/CHANGELOG.md`
- 自动化测试与基准工程：`tests/`、`scripts/stm32/test_stm32g031_swd.py`、`scripts/ag32/test_ag32vf303_swd.py`、`bench/ag32vf303_pll_test/`
