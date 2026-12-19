# CH32V30x FT2232H / FT232H USB-JTAG & UART 仿真器 (`FTDI_Sim_Workspace`)

基于 CH32V305 / CH32V307 内部 USBHS PHY 与 CherryUSB 实现的高速 FT2232H/FT232H 仿真固件：
- **Channel A (`MI_00`)**：Xilinx / Digilent 兼容 JTAG MPSSE，硬件 SPI1+DMA 加速最高 **36 MHz TCK**（4.05 MB Zynq-7020 `.bit` 烧录实测 **1.101 s / ~29.40 Mbps**）。
- **Channel B (`MI_01`)**：USART2 双向 DMA 串口，实测 **6 Mbps 连续 10 分钟（357.29 MB）0 误码**。
- **可选扩展接口 (`MI_02`)**：支持免驱共存自定义 **HID (CMSIS-DAP v1)** 或 **WinUSB (MS OS 2.0 / CMSIS-DAP v2)** 接口。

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

### 独立固件升级上位机 (`tools/ftlink_upgrader.py`)

支持免拆机、免换驱动（直接通过系统原生 FTDI D2XX 触发 Bootloader V2.0 并调用 WCH IAP 刷写 `.hex`/`.bin`）：

```powershell
# 列出所有 FTDI 设备及 FTLINK 序列号
python tools/ftlink_upgrader.py --list

# 查询 App / Bootloader 版本与当前编译标志
python tools/ftlink_upgrader.py --info

# 一键触发 Bootloader 并通过 USB IAP 升级固件（无需 WCH-Link）
python tools/ftlink_upgrader.py --flash App/build/CH32V30x_JtagCable.hex

# 启动图形界面（Tkinter）
python tools/ftlink_upgrader.py --gui
```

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

## 相关文档与测试套件

- 架构与协议设计：`docs/DESIGN.md`
- 硬件实测报告：`docs/TEST_REPORT.md`
- 版本变更记录：`CHANGELOG.md`
- 自动化测试：`tests/test_usb_mpsse_suite.py`、`tests/test_jtag_bypass_spi.py`、`tests/test_uart_6m_10min.py`、`tests/test_winusb_echo.py`
