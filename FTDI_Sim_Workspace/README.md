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

### 1. CMake 命令行选项（推荐，直接 `-D` 传入）

| 选项名 | 可选值 | 默认值 | 说明 |
|---|---|---|---|
| `FTDI_EXTRA_INTF` | `NONE` / `HID` / `WINUSB` | `NONE` | 在 FT2232H `MI_00`/`MI_01` 之后追加第 3 个 USB 复合接口 `MI_02`（占用 `EP5 IN 0x85 / OUT 0x05`）：<br>- `NONE`：标准双通道 FT2232H（USB SN `2026040501`）<br>- `HID`：64 B Vendor-Defined HID，Windows 免驱（CMSIS-DAP v1 传输就绪，SN `20260405H1`）<br>- `WINUSB`：512 B/64 B Bulk + MS OS 2.0 BOS 描述符，自动绑定 `WINUSB` 与 CMSIS-DAP v2 GUID `{CDB3B5AD-293B-4663-AA36-1AAE46463776}`（SN `20260405W1`） |
| `FTDI_FORCE_USB_FS` | `OFF` / `ON` | `OFF` | 强制 USBHS PHY 工作在 **Full-Speed (12 Mbps, 64 B MPS)** 模式，用于回退兼容测试或全速 Hub 联调 |
| `OC_TEST_MHZ` | `0` / `168` / `192` / `216` | `0` | 可选 PLL2 超频测试挡位（`0` 表示默认 144 MHz 生产主频；非零值仅用于实验室频率上限扫描） |

**常用组合示例**：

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
cmake -S App -B App/build -DFTDI_EXTRA_INTF=NONE -DFTDI_FORCE_USB_FS=OFF -DOC_TEST_MHZ=0
cmake --build App/build -j 8
```

### 2. 头文件 / 预处理器宏选项

| 宏定义 | 定义位置 | 默认值 | 说明 |
|---|---|---|---|
| `FTDI_DEV` | `App/User/usbd_ftdi/ftdi_dev_cfg.h` | `FT2232H` | 切换模拟芯片型号：`FT2232H`（双通道 JTAG+UART，PID `0x6010`）或 `FT232H`（单通道 JTAG，PID `0x6014`） |
| `USE_HWSPI` | `App/User/usbd_ftdi/ftdi.h`（支持 `-DUSE_HWSPI=0` 覆盖） | `1` | `1` 启用 SPI1+DMA 硬件 JTAG 加速（Mode 0, >=375 kHz, >=4 B）；`0` 退回纯 GPIO Bit-Bang |
| `DEBUGPRINT_ENABLE` | `App/User/main.h`（支持 `-DDEBUGPRINT_ENABLE=1` 覆盖） | `0` | `1` 开启 USART3 (`PB10`) 调试日志输出；生产构建保持 `0` 避免阻塞 USB/MPSSE |

## 相关文档与测试套件

- 架构与协议设计：`docs/DESIGN.md`
- 硬件实测报告：`docs/TEST_REPORT.md`
- 版本变更记录：`CHANGELOG.md`
- 自动化测试：`tests/test_usb_mpsse_suite.py`、`tests/test_jtag_bypass_spi.py`、`tests/test_uart_6m_10min.py`、`tests/test_winusb_echo.py`
