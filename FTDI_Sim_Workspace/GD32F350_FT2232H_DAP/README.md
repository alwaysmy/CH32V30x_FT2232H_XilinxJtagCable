# GD32F350_FT2232H_DAP — FT2232H JTAG + WinUSB CMSIS-DAP v2 二合一调试器固件

基于 **GD32F350G8**（Cortex-M4 @ 默认 **120 MHz**，64 KB Flash，8 KB SRAM，USBFS DWC2 全速 12 Mbps，4 组物理端点 `EP0–EP3`，320 words / 1,280 B 单口共享 FIFO SRAM）实现的自包含二合一调试仿真固件：

- **Channel A (`MI_00`, `EP1 IN 0x81` / `EP2 OUT 0x02`)**：官方 `ftdibus.sys` 免驱兼容的 FT2232H MPSSE JTAG（`PID=0x6010`），`SPI0` 硬件加速最高 **30.0 MHz**（120 MHz 默认主频），Vivado 2023.1.1 / `xsdb` 实测 2.08 MB Zynq XC7Z010 `.bit` 烧录 **`2.32 s` (`876–877.5 KiB/s`)**，并支持 `boot_hw_device`。
- **Channel B (`MI_01`, 仅描述符占位 `0x83`/虚 `0x04`)**：为满足官方 `ftdibus.sys` 硬编码双通道结构而保留的哑巴接口；固件不注册硬件 `EP4`，并在模拟 EEPROM 中关闭 Channel B VCP 标志，避免系统产生多余空 COM 口。
- **Channel C (`MI_02`, `EP1 OUT 0x01` / `EP2 IN 0x82`)**：Windows 10/11 免驱 **WinUSB (MS OS 2.0) 原生 CMSIS-DAP v2**，独立 `PB6/PB7/PB5` 引脚，与 `PA4–PA7` JTAG 零冲突，支持双口真并发调试；STM32G031 实测 **1–36 MHz 扫频 100% 通过**，OpenOCD 64 KiB Flash 读 **`217.6 KiB/s`** / SRAM 写 **`215.7 KiB/s`**。

> 详细架构设计、单口 FIFO 并发根因与加固机制见 [`docs/DESIGN.md`](docs/DESIGN.md)；完整版本变更记录见 [`CHANGELOG.md`](CHANGELOG.md)；三套 GD32F350 固件统一 PCB 引脚清单见 `GD32Projs/HARDWARE_PINOUT_GD32F350G8.md`。

---

## 1. 资源占用（Release `-Os`，Commit `c4abb22`）

| 资源项 | 实测占用 | 芯片总量 | 占用率 |
|---|---:|---:|---:|
| **Flash (`text + data`)** | **25,952 B** (`text=25,860 B`, `data=92 B`) | 65,536 B (64 KB) | 39.6% |
| **SRAM (`data + bss + 1 KB stack`)** | **5,188 B** (`data=92 B`, `bss=4,072 B`, `stack=1,024 B`, `heap=0`) | 8,192 B (8 KB) | 63.3% |

---

## 2. 硬件引脚分配（QFN28 / LQFP32 / LQFP48 统一映射）

所有引脚均位于 GD32F350G8 QFN28 实引出管脚内，且**不占用 `PA13/PA14`**，支持 Air32/DAPLink 免 NRST `--connect attach` 烧录。

| 功能组 | GD32F350 引脚 | 信号名 | 模式 / 备注 |
|---|---|---|---|
| **JTAG (`MI_00`)** | `PA4` | `JTAG_TMS` | GPIO 推挽输出 |
| | `PA5` | `JTAG_TCK` | `SPI0_SCK (AF0)` / GPIO |
| | `PA6` | `JTAG_TDO` | `SPI0_MISO (AF0)` / 输入上拉 |
| | `PA7` | `JTAG_TDI` | `SPI0_MOSI (AF0)` / GPIO |
| | `PA1` | `JTAG_nRST` | 可选 `ADBUS4`（开漏上拉） |
| **SWD (`MI_02`)** | `PB6` | `SWCLK` | GPIO 推挽输出（无 SPI 复用） |
| | `PB7` | `SWDIO` | GPIO 推挽 / 上拉输入（无 SPI 复用） |
| | `PB5` | `SWD_nRST` | 开漏 + 上拉 |
| | `PA0` | `nTRST` | DAP 预留 |
| **系统 / USB** | `PB0` | `LED` | 推挽输出，高电平点亮 |
| | `PA11` / `PA12` | `USBFS_DM` / `DP` | USB 1.1 Full-Speed 12 Mbps |
| | `PF0` / `PF1` | `HXTAL` | 外部 8 MHz 晶振（USBFS 必需） |
| | `PA13` / `PA14` | `SELF_SWD` | 芯片自身烧录口（固件绝不复用） |

---

## 3. 快速构建与烧录

### 环境依赖
- `arm-none-eabi-gcc`（默认路径在 `gd32_bsp/cmake/arm-none-eabi.cmake` 中配置）
- CMake >= 3.16 + Ninja
- `pyocd`（用于通过 SWD 烧录 GD32F350G8）

### 默认构建（120 MHz，FT2232H + WinUSB CMSIS-DAP v2）

```powershell
cd D:\MyProjects\2_MyDesigns\MCU_JTAG_Simulator\FTDI_Sim_Workspace
cmake -S GD32F350_FT2232H_DAP -B GD32F350_FT2232H_DAP/build-release -G Ninja
cmake --build GD32F350_FT2232H_DAP/build-release -j 8
```

### 常用编译选项覆盖（`build_options.cmake` / `User/board_cfg.h`）

| 选项 | 可选值 | 默认值 | 说明 |
|---|---|---|---|
| `BOARD_PROFILE` | `GD32F350G8` | `GD32F350G8` | 选择 GD32F350G8 平台与 ARM GCC 工具链 |
| `GD32_SYSCLK_MHZ` | `0` / `96` / `120` / `144` / `168` | `0`（沿用 `board_cfg.h` 默认 **`120`**） | 系统主频（均保持精确 48 MHz USBFS 时钟；`96` 官方上限 24 MHz SPI0，`120` 默认精确 30 MHz SPI0） |
| `FTDI_EXTRA_INTF` | `WINUSB` / `NONE` | `WINUSB` | 启用 `MI_02` WinUSB CMSIS-DAP v2（GD32 二合一默认开启） |
| `DAP_PACKET_COUNT` | `1`（`board_cfg.h`） | `1U` | 强制严格半双工 1-in-flight，规避 GD32F350 1.25 KB 单口 FIFO 并发冒险 |
| `LED_STATUS_ENABLE` | `ON` / `OFF` | `ON` | `PB0` 状态指示 LED |
| `FTDI_UID_SERIAL` | `ON` / `OFF` | `ON` | 基于芯片 96-bit UID 自动派生唯一序列号（JTAG `71CCCBA` / DAP `GD71CCCBW`） |

```powershell
# 示例：切换回 96 MHz 官方规格主频（SPI0 最高 24 MHz）
cmake -S GD32F350_FT2232H_DAP -B GD32F350_FT2232H_DAP/build-release -G Ninja -DGD32_SYSCLK_MHZ=96
cmake --build GD32F350_FT2232H_DAP/build-release -j 8
```

### 烧录到 GD32F350G8（Air32 DAPLink 示例）

```powershell
pyocd flash -u <Air32_UID> -t gd32f350g8 --connect attach -f 100k `
  GD32F350_FT2232H_DAP/build-release/GD32F350_FT2232H_DAP.elf
```

---

## 4. 实机验证与基准汇总（120 MHz 默认固件，`c4abb22` / `c143dbb`）

| 测试场景 | 目标硬件 / 驱动 | 实测结果 | 状态 |
|---|---|---|---|
| **Vivado `program_hw_devices` @ 30 MHz** | Zynq `XC7Z010` (`2,083,854 B` `.bit`) | **`2,319 ms` / `877.5 KiB/s`**，`DONE_PIN=1, CRC_ERROR=0` | PASS |
| **Vivado `boot_hw_device` @ 30 MHz** | Zynq `XC7Z010` (`BOOT_MODE=0x05`) | **`260 ms`**，`Device boot from configuration memory successful`，`CRC_ERROR=0` | PASS |
| **`xsdb fpga -f` 扫频 + 30 MHz 5 连烧** | Zynq `XC7Z010` (`2,083,854 B` `.bit`) | 6 MHz `203.6 KiB/s`；15 MHz `491.4 KiB/s`；**30 MHz 5/5 PASS (`679–875.7 KiB/s`)** | PASS |
| **`xsdb` PS OCM 4 KiB 读校验** | Zynq `XC7Z010` (`0xFFFF0000`) | 6 MHz **`60.6 KiB/s`** (+42%)；15 MHz **`63.5 KiB/s`** (+49%) | PASS |
| **D2XX 512 KB `0x39` 全双工 BYPASS** | Zynq `XC7Z010` | 6/15/30 MHz 全部 **0 误码**；30 MHz **`450.0 KiB/s`** | PASS |
| **D2XX 2 MB `0x19` 纯发送流** | Zynq `XC7Z010` (每挡 3 轮) | 6 MHz `218.4` / 15 MHz `627.2` / **30 MHz `930.5 KiB/s`**（9/9 PASS） | PASS |
| **SWD 扫频与压力测试 (`GD71CCCBW`)** | `STM32G031` (OpenOCD / pyOCD) | **1–36 MHz 100% PASS**；OpenOCD 写 SRAM **`215.7 KiB/s`** / 读 Flash **`217.6 KiB/s`**；pyOCD 写 `180.1` / 读 `183.8 KiB/s`；400 KiB 连续压测 `177.0 KiB/s` 0 错 | PASS |
| **JTAG + SWD 真并发压测** | `XC7Z020` + `STM32G031` | `verify_dual_jtag_swd.py` 20/20 JTAG + 20/20 SWD (`0.38 s`)；**双口重负载 Flash 并发**：`71CCCBA` 30 MHz QSPI Flash 4 KiB 擦写校验与 `GD71CCCBW` 4/4 轮 STM32G031 Flash 擦写同时 0 误码通过 | PASS |
| **Zynq-7020 QSPI Flash 30 MHz 擦写** | `XC7Z020` + Winbond `W25Q256` (`0x1940EF00`) | 4 KiB 备份 (`2.51 s`) → 擦除查空 (`86 ms`) → 写入校验 (`2.72 s / 2.46 s`, 0 误码) → 无损还原 | PASS |

---

## 5. 自动化回归脚本清单 (`scripts/`)

| 脚本 | 用途 |
|---|---|
| `scripts/test_zynq_fpga_dl.tcl` | `xsdb` 6/15/30 MHz Zynq-7010 真实 `.bit` 下载与 `DONE` 校验 |
| `scripts/test_vivado_boot_device.tcl` | Vivado Hardware Manager 30 MHz `program_hw_devices` + `boot_hw_device` 回归 |
| `scripts/test_zynq7020_qspi_gd32.tcl` | `xsdb` 30 MHz Zynq-7020 QSPI Flash (`W25Q256`) 4 KiB 读/擦/写/校验/还原回归 |
| `scripts/verify_dual_jtag_swd.py` | FTDI JTAG + WinUSB CMSIS-DAP v2 真并发交叉压测 |
| `scripts/bench_deep_stress.py` | D2XX `0x19` / `0x39` 大包吞吐与位精确度压测 |
