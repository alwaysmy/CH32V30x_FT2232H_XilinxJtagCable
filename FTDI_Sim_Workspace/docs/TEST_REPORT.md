# CH32V30x FT2232H/FT232H 仿真器测试报告

> **测试日期**: 2026-12-19  
> **被测硬件**: `PMODMaster_CH32V30x_20260405` (CH32V307RCT6, USB SN `2026040501`, EEPROM SN `012345A`/`012345B`, `PID_6010`, Ch B `COM9`)  
> **目标开发板**: `HelloFPGA-7020` (`xc7z020clg484-2`, `PL IDCODE = 0x23727093`, `ARM DAP = 0x4BA00477`, 杜邦线飞线连接, 串口 `PA2 <-> PA3` 自环)  
> **软件环境**: Microsoft Windows 10 专业版 (10.0.19045 / 22H2, 64 位) + 官方 FTDI D2XX/VCP 驱动 + Xilinx Vivado 2018.3 / 2023.1.1 + XSDB + Python 3 (`pyserial` / `ctypes` D2XX)

---

## 1. 测试总览

| 测试类别 | 测试脚本 / 工具 | 状态 | 关键指标 / 结论 |
|---|---|---|---|
| **基线验证 & IDCODE** | `tests/test_idcode_d2xx.py` | **PASS** | 准确识别 `ARM DAP 0x4BA00477` + `PL 0x23727093`，与原版固件行为一致 |
| **USB/MPSSE 协议全项** | `tests/test_usb_mpsse_suite.py` | **PASS** | EEPROM CRC16、Latency Timer (1~255 ms)、Bitmode、GPIO `0x81/0x83`、Bad Command `0xFA` 全通过 |
| **SPI1 DMA 跨包旁路测试** | `tests/test_jtag_bypass_spi.py` | **PASS** | 64 KB 超长指令跨 512 B USB 包零拷贝移位回读 100% 一致 |
| **Vivado 2018.3 & 2023.1 烧录** | `tests/vivado_reg_test.tcl` / `vivado_36m_test.tcl` | **PASS** | 36 MHz + Ping-Pong OUT 双缓冲下 4.05 MB bitstream 烧录最快 **1.101 s (~29.40 Mbps)**，较 Bit-Bang 提速 **12.9×** |
| **Vivado ILA + VIO 在线调试** | `tests/vivado_ila_vio_test.tcl` | **PASS** | VIO 多模式写读 (`0xA5/0x3C/0xF0/0x5A`) 100% 匹配，ILA 1024 采样点完整捕获 |
| **Zynq PS ARM DAP / XSDB** | `tests/xsdb_ps_test.tcl` | **PASS** | 识别 Cortex-A9 #0/#1、OCM 读写校验、PS 寄存器回读全通过 |
| **JTAG 频率上限与超频扫描** | `tests/run_oc_sweep.ps1` | **PASS** | 实测无误码上限 **36 MHz (`144 MHz / 4`)**；42/48/54/72 MHz 边界失效特征完整记录 |
| **USB Full-Speed 回退** | `FTDI_Sim_Workspace` FS 枚举 | **PASS** | 64 B MPS 动态切换，JTAG 与 UART 均正常通信 |
| **Efinity `hiftdi` 静态审计** | 主机 Efinity Python 源码分析 | **DONE** | 定位旧版状态机风险点，确认新版已覆盖跨包与 GPIO 状态回读 |
| **串口多波特率 & 6 Mbps 10 分钟打流** | `tests/test_uart_dual_stress.py` / `test_uart_6m_10min.py` | **PASS** | 9600~6M 扫频 0 误码；6 Mbps 10 分钟 (600.02 s) 双向收发 **357.29 MB**，有效速率 **5.95 Mbps**，**0 误码 / 0 超时** |

---

## 2. JTAG 性能基准与超频频率上限扫描 (HelloFPGA-7020)

测试载荷：`bench/zynq_ila_vio/top.bit`（**4,045,665 字节**），通过 Vivado 2023.1.1 Hardware Manager 连续执行器件识别、Bitstream 下载、启动状态寄存器回读（`DONE=1`, `CRC_ERR=0`, `INIT_B=1`）以及 VIO/ILA 校验。

| 系统主频 (PLL) | SPI1 分频 | 实际 TCK | 主机请求频率 | 4.05 MB 烧录耗时 | 有效吞吐 | 加速比 (vs Bit-Bang) | 测试结果与失效现象 |
|---|---|---|---|---|---|---|---|
| 144 MHz (默认) | Bit-Bang | ~2.3 MHz | 15 MHz | 14,226 ms | 2.28 Mbps | 1.0× | **PASS**（基线） |
| 144 MHz (默认) | `/8` | **18.0 MHz** | 15 MHz | 2,132 ~ 2,288 ms | 14.15 ~ 15.18 Mbps | 6.7× | **PASS** (`DONE=1, CRC_ERR=0`, VIO + ILA PASS) |
| **144 MHz (默认)** | **`/4`** | **36.0 MHz** | **30 MHz** | **1,268 ~ 1,405 ms** | **23.04 ~ 25.52 Mbps** | **11.2×** | **PASS（无误码上限）**，连续 3 次 `.bit` + VIO (`a5/3c/f0/5a`) + ILA 1024 采样全通过 |
| 168 MHz (PLL2 OC) | `/4` | 42.0 MHz | 30 MHz | — | — | — | **FAIL** — MCU 启动 & USBHS 枚举 & 识别 `xc7z020` 成功，但在 `program_hw_devices` 阶段报 `Labtools 27-3303 / 27-3165 (End of startup status: LOW)` |
| 192 MHz (PLL2 OC) | `/4` | 48.0 MHz | 30 MHz | — | — | — | **FAIL** — MCU 启动 & USBHS 枚举 (`012345A`) 成功，`open_hw_target` 报 `Labtools 27-2269 (No devices detected on target)` |
| 216 MHz (PLL2 OC) | `/4` | 54.0 MHz | 30 MHz | — | — | — | **FAIL** — 同上，MCU 与 USBHS 稳定运行，杜邦线 JTAG 链路在 54 MHz 下无法扫描到链上器件 |
| 144 MHz (默认) | `/2` | 72.0 MHz | 30 MHz | — | — | — | **FAIL** — `program_hw_devices` 可完成至 `DONE=HIGH`，但 `refresh_hw_device` 回读 TDO 报 `Labtools 27-2312 (Device xc7z020_1 is no longer available)`；72 MHz 已超出 Zynq-7020 官方 66 MHz JTAG 上限且超过杜邦线 TDO 建立/保持窗口 |

**结论**：
1. 在当前 **CH32V307 + 杜邦线 + HelloFPGA-7020** 物理链路上，**36 MHz（默认 144 MHz 主频 `/4` 分频）是完全无误码的最高可靠频率**，无需超频即可获得 25.52 Mbps 有效烧录速率。
2. 42 MHz 以上（42 / 48 / 54 / 72 MHz）MCU 核心与 USBHS PHY 均能正常启动枚举，失效完全发生在 JTAG 物理层时序（杜邦线寄生电感/电容与 TDO 采样窗口偏移），因此生产固件保持 **144 MHz 默认主频 + 36 MHz SPI1 上限**。

---

## 3. Vivado 2018.3 / 2023.1 与 XSDB 深度功能验证

1. **Vivado 2018.3 & 2023.1.1 交叉验证**：
   - 两个版本的 `hw_server` 均免驱识别 Digilent/FT2232H 线缆（SN `012345A`），正确枚举 `arm_dap_0` 与 `xc7z020_1`。
   - 烧录后读取 `CONFIG_STATUS` 寄存器确认 `DONE=1`、`INIT_B=1`、`CRC_ERROR=0`。
2. **VIO + ILA 在线调试（36 MHz TCK）**：
   - 自建 `bench/zynq_ila_vio` 工程包含 32-bit 计数器 + VIO（8-bit 读写探针）+ ILA（1024 深度）。
   - VIO 依次写入 `0xA5`、`0x3C`、`0xF0`、`0x5A` 并回读验证全部精确匹配；ILA 触发采集 1024 帧波形数据完整回传无断帧。
3. **Zynq PS ARM DAP (`xsdb`) 验证**：
   - 通过 `xsdb` 连接 `APU / ARM Cortex-A9 MPCore #0`，读取芯片 ID 与状态寄存器、向 OCM (`0x00000000` / `0xFFFF0000`) 写入并回读测试向量 100% 校验一致。

---

## 4. Channel B 高速串口测试 (`COM9`, `PA2 <-> PA3` 自环)

### 4.1 多波特率阶梯扫频 (`tests/test_uart_dual_stress.py`)
测试波特率：`9600`, `115200`, `921600`, `1500000`, `3000000`, `4500000`, `6000000` bps：
- 全部挡位双向收发校验 **0 误码、0 丢包**。
- 实测 JTAG + UART 并发时，高波特率串口在 JTAG 密集突发期间可能出现偶发短时同步波动（用户已确认此极限并发边界暂不作为阻塞项）。

### 4.2 6 Mbps 10 分钟持续打流压测 (`tests/test_uart_6m_10min.py`)
- 测试命令：`python tests/test_uart_6m_10min.py COM9 6000000 600`
- 最终结果：**PASS**
  - 持续时长：**600.02 s**（10 分钟）
  - 双向吞吐：TX `357,289,984 B` (**357.29 MB**) / RX `357,289,984 B` (**357.29 MB**)，共 `87,229` 个数据块
  - 有效速率：**5.95 Mbps**（达到 6 Mbps 8N1 物理线速的 **99.2%**）
  - 误码与超时：`MISMATCHES = 0`、`TIMEOUTS = 0`、`FIRST_ERR = None`

---

## 5. Efinity `hiftdi` 静态审计摘要

因现场暂无 Efinity 开发板，对主机已安装的 Efinity Python 软件栈（`hiftdi` 模块）进行了静态路径审计：
- **发现的旧版潜在失败路径**：
  1. `hiftdi` 初始化阶段频繁组合 `0x80`/`0x82` 与 `0x81`/`0x83` 校验通道引脚电平，旧版写死固定回传值在非 Xilinx 拓扑下存在误判风险。
  2. 大块比特流下发时单条 MPSSE 写指令跨越多个 512 B USB 包，旧版状态机在边界切换时存在 `m_len` 计数与响应包刷新不同步隐患。
  3. Efinity 依赖 `SIO_SET_LATENCY_TIMER` 与 `0x87` (`SEND_IMMEDIATE`) 实现低延迟交互。
- **新版适配确认**：上述三条路径均已在新版 `ftdi_mpsse.c` 与 `usbd_ftdi.c` 中按规范实现并通过协议套件自动化验证，具备高置信度；待后续接入 Efinity 硬件板卡即可执行最终端到端回归。

---

## 6. 强制 USB Full-Speed 回退基线（GD32 移植参考）与复合接口 (`MI_02` HID / WinUSB) 实测

### 6.1 强制 USB Full-Speed (12 Mbps, 64 B MPS) 完整性能基线 (`-DFTDI_FORCE_USB_FS=ON`)
- **枚举确认**：Windows 10 专业版 (10.0.19045) 下 D2XX `FT_GetDeviceInfoDetail` 实测 `012345A` / `012345B` 的 `Flags = 0x0`（`FT_FLAGS_HISPEED = 0`，确认为 Full-Speed 64 B MPS）；同机 A7 板 `2025100501` 仍为 `0x2 (HS)`。
- **协议与功能验证**：`tests/test_usb_mpsse_suite.py` 全部 7 项通过、`tests/test_jtag_bypass_spi.py` 2048 B @ 18 MHz SPI1+DMA 100% 逐位一致；Vivado 2023.1.1 下 VIO (`a5/3c/f0/5a`) 与 ILA 1024 采样捕获全通过。
- **FS 持续吞吐基线表**（`tests/test_fs_baseline.py` + `tests/vivado_36m_test.tcl`，供后续 GD32 全速移植对比）：

| 测试项目 | 载荷 / 条件 | 实测耗时 / 吞吐 | 状态与说明 |
|---|---|---|---|
| **Vivado 4.05 MB `.bit` 烧录** | `top.bit` (4,045,665 B), 36 MHz SPI1+DMA | **4,464 ~ 4,973 ms (~6.51 ~ 7.25 Mbps, ~906 KB/s)** | **PASS**（连续 3 次 `DONE=1, CRC_ERR=0`，VIO + ILA 全通过；对比 HS 为 1,101 ms / 29.40 Mbps） |
| **D2XX JTAG 纯写入突发** | 256 KB (`0x19` 32 KB 分块) | **273.8 ms -> 7.66 Mbps (934.9 KB/s)** | **PASS**（已接近 USB 1.1 FS Bulk ~950 KB/s 理论上限） |
| **D2XX JTAG 全双工读写** | 64 KB 内部环回 (`0x84` + `0x39`) | **239.6 ms -> 2.19 Mbps (267.1 KB/s)** | **PASS**（0 误码） |
| **FS 串口 1.00 Mbps 持续流** | 全双工并发 3.05 s, 303 KB | **0.80 Mbps（8N1 有效线速 99.5%）** | **PASS**（0 误码；注：8N1 1 字节含起止位共 10 bit，1 Mbps 波特率理论净载荷上限为 0.80 Mbps） |
| **FS 串口 2.00 Mbps 持续流** | 全双工并发 3.03 s, 602 KB | **1.59 Mbps（8N1 有效线速 99.5%）** | **PASS**（0 误码） |
| **FS 串口 4.50 Mbps 持续流** | 全双工并发 3.02 s, 1.39 MB | **3.69 Mbps（8N1 有效线速 ~100%）** | **PASS**（0 误码） |
| **FS 串口 6.00 Mbps 全双工** | 双向 6 Mbps 需 ~11.6 Mbps 原始 USB 带宽 | 丢包（超出 USB 1.1 FS ~9.5 Mbps 可用 Bulk 总线带宽） | **预期物理上限**（全双工稳定建议 <= 2~4.5 Mbps，单向或 HS 模式可稳跑 6 Mbps） |

### 6.2 FT2232H + 自定义 HID (`MI_02`, `-DFTDI_EXTRA_INTF=HID`) 实测
- **免驱枚举**：Windows 10 专业版下 `MI_00` (`FTDIBUS`)、`MI_01` (`FTDIBUS` -> VCP)、`MI_02` (`HIDClass` 符合 HID 标准的供应商定义设备) 全部 `Status=OK`。
- **三接口并发验证**：D2XX BYPASS 2048 B @ 18 MHz SPI1+DMA 100% 一致；VCP 6 Mbps 1.20 MB 自环 0 误码；HID `EP5 (0x05/0x85)` 5 组 64 B Report 往返回显全部通过。

### 6.3 FT2232H + WinUSB (`MI_02`, `-DFTDI_EXTRA_INTF=WINUSB`) 实测
- **免驱枚举**：通过 `bcdUSB = 0x0210` + BOS + MS OS 2.0 Descriptor Set（仅定向 `MI_02`，保留 `bcdDevice = 0x0700` 与 `MI_00/MI_01` 给 FTDI），Windows 10 专业版自动为 `MI_02` 加载系统自带 `WINUSB` 驱动并注册 CMSIS-DAP v2 设备接口 GUID `{CDB3B5AD-293B-4663-AA36-1AAE46463776}`，无需 Zadig 或自定义 INF：
  - `MI_00`: `USB Serial Converter A` (`FTDIBUS`, `Status=OK`)
  - `MI_01`: `USB Serial Converter B` (`FTDIBUS`, `COM12`, `Status=OK`)
  - `MI_02`: `FTLINK WINUSB` (`WINUSB`, `Status=OK`)
- **三接口实测 (`tests/test_winusb_echo.py` + `tests/test_jtag_bypass_spi.py`)**：
  - WinUSB Bulk `EP5 (0x05 -> 0x85)`：16 B / 64 B / 256 B / 512 B 往返回显全部 **PASS**。
  - Channel A (`012345A`)：实板 `XC7Z020 + DAP` BYPASS 2048 B @ 18 MHz SPI1+DMA **100% 逐位一致**。
  - Channel B (`COM12`)：6 Mbps 64 KB 串口自环 **0 误码**。


## 7. v1.4.0 生产化工具链与 Bootloader V2.0 端到端实测

- **UID 唯一序列号派生验证**：烧录 Bootloader V2.0 + App V1.4.0 后，Windows 10 专业版（10.0.19045）通过 D2XX 自动枚举出基于 96-bit 硬件 UID 派生的唯一序列号 **`1549C1A` / `1549C1B`**（UID Hash `0x331549C1`，EEPROM CRC16 校验通过），与同机旧 A7 板 `2025100501` 零冲突。
- **免驱版本查询 (`tools/ftlink_upgrader.py --info`)**：在原生 FTDI 驱动下通过 MPSSE `0xF0` 魔术指令毫秒级回读 `App V1.4.0 | BL V2.0.0 | FT2232H (Extra Intf: NONE) | High-Speed (480M) | HWSPI=True, UID_SN=True, BTN=False, nRST=False, VREF=False`。
- **零 WCH-Link 全流程 USB IAP 升级闭环 (`python tools/ftlink_upgrader.py --flash App/build/CH32V30x_JtagCable.hex`)**：
  - D2XX 软触发进入 Bootloader V2.0（`4348:55E0`） -> 擦除 (`1 ms`) -> 烧录 `27,560 B` (`2,298 ms`) -> 校验 (`352 ms`) -> 自动跳转新 App -> 500 ms 稳定运行后自动清除装甲 B `BKP_DR1/DR2` -> 上位机自动回读确认 `App V1.4.0 / BL V2.0.0`，全程耗时 **6.83 s**，一次通过。
- **功能回归**：`tests/test_usb_mpsse_suite.py` 全 7 项 **PASS**；`tests/test_jtag_bypass_spi.py` 实板 `XC7Z020 + DAP` 2048 B @ 18 MHz SPI1+DMA **100% 逐位一致**；条件编译开关全开（`BTN=ON, NRST=ON, VREF=ON`）0 警告编译通过。

## 8. v1.5.0 免驱 WinUSB Bootloader V2.1.0 与 C# `FTLinkStudio` 实测

- **Windows 10 自动绑定系统 `WINUSB` 验证**：软触发进入 Bootloader V2.1.0 后，`Get-PnpDevice` 确认枚举为 `USB\VID_4348&PID_55E1\FTBL2100`，`Class = USBDevice`，`Service = WINUSB`，`Status = OK`，彻底脱离 CH375 驱动。
- **原生 C# WinUSB 闭环升级实测 (`FTLinkStudio.exe --flash App/build/CH32V30x_JtagCable.hex --sn 1549C1A`)**：
  - 连续两轮端到端实测（含完整 App `V1.5.0` -> D2XX `0xF0` 软触发 -> WinUSB `4348:55E1` `CMD_IAP_INFO` 识别 `FTLINK-BL V2.1.0` -> `CMD_IAP_ERASE` -> `27,560 B` 烧录 -> 全片校验 -> `CMD_IAP_END` 自动重启 -> 回读验证 `APP=V1.5.0 BL=V2.1.0 USB=HS`），全程 **~4 s**，0 错误、无需 `WCHIAPToolCLI.exe`。
- **MPSSE 与 JTAG 回归**：`tests/test_usb_mpsse_suite.py` 全 7 项（默认未启用扩展引脚配置下的 T-USB-07 影子寄存器与 `0xD0/0xFF` Vivado 兼容掩码）**PASS**；`tests/test_jtag_bypass_spi.py` 实板 `XC7Z020 + DAP` 2048 B @ 18 MHz SPI1+DMA **100% 逐位一致**。
- **DeepSeek (`omp-deepseek-flash`) 审查闭环**：修复 Bootloader WCID Properties 长度（`0x8E/0x84 -> 0x8C/0x82`）、产品名字符串截断（`0x2A -> 0x2C`）、USBFS `CMD_IAP_INFO` 响应、`CMD_IAP_VERIFY` 长度越界校验、VREF_DET (`ADBUS7`) 防误输出保护、复位/退出 MPSSE 自动释放扩展 GPIO、默认 `ADBUS6` 由 `PB6` (USBHS_DM) 改至 `PB8`，以及 `D2xxNative.cs` 硬件标志位解码对齐。

## 9. v1.6.0 CMSIS-DAP v2 纯 Bit-Bang SWD C 级优化与对比实测 (PMODMaster)

- **硬件接线与配置**：`PMODMaster_CH32V30x_20260405` (`CH32V307RCT6`, D2XX SN `1549C1A`, USB `XL1549C1W`)，J105 实际连线修正 `SWD_DIO_PIN = PB14`、`SWD_DIO_IN_PIN = PB15`，`DAP_ID_PACKET_COUNT = 1`，连接 Cortex-M4 目标板（`DPIDR 0x2ba01477`、`CPUID 0x410fc241`）。
- **反汇编根因与优化措施**（`App/User/dap/dap_phy_ch32v30x.c`）：
  - 优化前（全局 `-Os`）：`swdio_read`、`swd_write_bit_fast`、`swd_write_bit`、`swd_read_bit` 均未被内联，单个 32-bit Word 传输产生 **45 次 `jal`/`ret` 调用**，且函数内反复重新加载 `GPIOB` 基址 `0x40010c00`。
  - C 级优化：热路径函数统一加 `__attribute__((always_inline))`，`dap_phy_swd_transfer` 加 `__attribute__((optimize("O2")))`；`swd_write_bit_fast` 在同端口时合并为单次 `BSHR` 原子写入（同时置 DIO 与拉低 SWCLK，去分支）；8-bit Request Header 与 3-bit ACK 在高速路径同样走 `fast` 内联。
  - 优化后 `riscv-wch-elf-objdump` 确认 `dap_phy_swd_transfer` 内 **`jal` 计数降为 0**。
  - **是否需要手写 RISC-V 汇编**：不需要。`-O2` + `always_inline` 后瓶颈已转移到 CH32V30x APB2 GPIO 访问延迟、目标板 SWD 建立时间与 USB 往返，手写汇编额外收益预计 `< 10%`，且影响后续 GD32 / ESP32 移植。
- **`pyocd` 16 KB Flash 双次读回校验对比**（全程 0 错误）：

| 请求 SWD 频率 | 优化前耗时 (ms) | 优化前吞吐 (KB/s) | 优化后耗时 (ms) | 优化后吞吐 (KB/s) | 提升幅度 |
|---|---|---|---|---|---|
| 1 MHz | 337.9 | 47.4 | **203.8** | **78.5** | **+65.6%** |
| 4 MHz | 113.9 | 140.5 | **48.2** | **331.9** | **+136.2%** |
| 8 MHz | 51.2 | 312.2 | **30.2** | **529.7** | **+69.7%** |
| 12 MHz | 51.3 | 312.2 | **31.7** | **505.3** | **+61.9%** |
| 16 MHz | 51.0 | 313.8 | **30.0** | **534.1** | **+70.2%** |
| 20 MHz | 50.9 | 314.5 | **30.0** | **532.6** | **+69.3%** |

## 10. A7 (`CH32V305GBU6`) FT2232H 适配与 Vivado 全功能实测

- **板卡与固件配置**：`BOARD_PROFILE=A7_CH32V305`（`CH32V305GBU6`, `ChipID 0x305b0568`, UID `cd-ab-a0-96-a7-bc-14-ff`），`SPI3` 重映射 JTAG（`PC10=TCK, PC11=TDO, PC12=TDI, PD2=TMS`, `DMA2_Ch1/2`），`UART7`（`PC2=TX, PC3=RX`, `DMA2_Ch8/9`, `COM17`），`FTDI_EXTRA_INTF=NONE`，`BOOTLOADER_BTN_ENABLE=0`（避开 `PA8=MCU_IO1`）。
- **Windows 10 枚举与 `XLinkStudio --info` 回读**：
  - USB 复合设备 `USB\VID_0403&PID_6010\XL19E80D`，Port A 为 `USB Serial Converter A` (`19E80DA`)，Port B 为 `USB Serial Converter B` -> `USB Serial Port (COM17)` (`19E80DB`)，与同机 PMODMaster (`1549C1A`/`1549C1B`) 零冲突。
  - `XLinkStudio.exe --info --sn 19E80DA --json`：`AppVersion = V1.6.0`, `BootloaderVersion = V2.1.0`, `ExtraIntfName = NONE`, `Uid32Hex = 0x0DE8198C`, `IsUsbHighSpeed = true`, `HwFlagsSummary = HWSPI, UID_SN, FT2232H`。
- **Vivado 2018.3.1 实测（目标 `xc7a35t` + `W25Q128BV` 16 MB SPI Flash）**：

| 测试项 | 状态 | 实测结果 |
|---|---|---|
| JTAG 识别与高频扫描 | **PASS** | `xc7a35t_0`（`IDCODE 0x0362D093`），**15 MHz & 30 MHz** 均稳定刷新 |
| Boot from Flash (`boot_hw_device`) | **PASS** | `Done pin status: HIGH`，`DONE=1`，`BOOT_STATUS=0x00000001` |
| 间接编程 Bitstream 加载 | **PASS** | `program_hw_devices` 耗时 5 s，`End of startup status: HIGH` |
| SPI Flash 全片回读 (`readback_hw_cfgmem`) | **PASS** | 识别 `EF 40 18`（`w25q128bv`），**16,777,216 B 耗时 46.96 s（~357 KB/s）** |
| 回读数据头校验 & 恢复启动 | **PASS** | 命中 Xilinx 7 系列同步字 `00 00 00 BB 11 22 00 44 ... AA 99 55 66`，回读后 `boot_hw_device` 恢复 `DONE=1` |

## 11. WCH-LinkE / `wlink` / OpenOCD 烧录排查记录

- **工具目录**：`tools/production/` 已归档独立版 `wlink.exe`（`0.1.1`）与纯 ASCII/CRLF 一键脚本 `provision_wlink.bat`（优先调用 MounRiver WCH OpenOCD，回落至 `wlink.exe`）。
- **已验证的工具限制（交叉核对 `wch-debug-tool`）**：
  1. **OpenOCD 多探针限制**：WCH OpenOCD `wlinke` 驱动在多根 WCH-LinkE 并插时无法可靠选择非 0 号探针（`wlink_set_index 1` 失败），量产或调试时应仅保留目标探针在 `index 0`。
  2. **OpenOCD 页擦除白名单限制**（参考 `wch-debug-tool` `wlinke.c:2040`）：`CH32V305CCT6` 与 `CH32V307RCT6` 不在内置页擦除白名单内，直接 `program` 会触发整片擦除，保留 IAP 时应使用 `wlink flash`（不带 `-e`）或在 `init` 前执行 `page_erase`。
  3. **A7 `CH32V305GBU6` + WCH-LinkE `02468F0686E2` (v2.18) 的 EP2 写 Flash 超时**：该组合在 `wlink 0.1.1` 与 WCH OpenOCD 下调用内置 `WriteFlash`（EP2 批量写）均在 5 s 后超时，而直接通过 OpenOCD 解锁 `FLASH->KEYR` 写半字完全正常。最终通过 OpenOCD `load_image` 将 92 B 写 Flash 小程序与 Bootloader 载入 SRAM 执行并 `verify_image` 通过，复位后枚举出 `4348:55E1` WinUSB Bootloader，再由 `XLinkStudio --flash` 走 USB 2.0 HS 完成 App 升级。
- **`provision_wlink.bat` 语法修正**：已将 `set "BL_OCD=..."` 变量替换移出 `if (...)` 代码块，并移除 `echo` 文本内的裸括号，避免 `cmd.exe` 解析报错。

## 12. 串口回环、三路并发（JTAG + UART + CMSIS-DAP v2）与双模型代码审查收口

- **UART 回环验证**：
  - `COM14`（PMODMaster `USART2 PA2<->PA3` 短接）@ 115200 bps：`1024/1024 B` 完整回环通过（91.9 ms，0 误码）。
  - `COM17`（A7 `UART7 PC2/PC3` -> FPGA Bank34 `N4/N3`）@ 115200 bps：端口正常打开并完成 1024 B 发送，`rx=0`（符合预期，当前 FPGA 固件未短接 `N4<->N3`）。
- **PMODMaster 三路并发压力实测**（同一 USB 2.0 HS 复合设备 `VID_0403&PID_6010` 同时开启）：
  - `MI_00` JTAG（`1549C1A`，MPSSE 内部回环 `0x84`）：**15/15 x 2 KB PASS**（`269.6 KB/s`，0.11 s，0 错包）。
  - `MI_01` UART（`COM14`，1 Mbps 外接回环）：**15/15 x 2 KB PASS**（`30,720 / 30,720 B`，0 错字节）。
  - `MI_02` CMSIS-DAP v2（`XL1549C1W`，16 MHz 实连 Cortex-M4）：**10/10 x 16 KB PASS**（`269.2 KB/s`，0.59 s，0 错误）。
- **双模型代码审查（GPT-6.3-Astra-Low + DeepSeek-V4.1-Flash）关闭项**：
  1. `App/User/dap/dap_core.c`（P0/P1/P2）：为 `handle_dap_info()` 与 `ID_DAP_ResetTarget` 补齐 `resp_max` 边界检查并在 `dap_core_execute()` 防护无符号下溢；修正 `handle_dap_transfer()` 提前退出时的 `items_consumed` 跳过计数偏差与 `count==0` 默认 `SWD_ACK_OK`；在 `handle_dap_transfer()` / `handle_dap_transfer_block()` 读循环前限制最大输出字数，杜绝 `resp_count` 与实际返回字数不一致；`ID_DAP_TransferAbort` 按规范不回包，`ID_DAP_WriteABORT` 校验 SWD ACK。
  2. `App/User/dap/dap_transport_usb.c`（P1）：检查 `usbd_ep_start_write()` 返回值，发送启动失败时立即清零 `s_tx_busy` 防止端点永久死锁。
  3. `App/User/dap/dap_phy_ch32v30x.c`（P2）：`dap_phy_swj_pins()` 未连接时不再无条件改写 `nRST`，仅在 `pin_sel` 选中 `nRESET` 时驱动。
  4. `App/User/board_cfg.h`（P1）：按 `SWD_SPI_DUAL_WIRE` 自动切换引脚宏（`0` 时保持当前单线 `PB14` Bit-Bang；`1` 时自动映射为 `PB15=SPI2_MOSI` 输出 + `PB14=SPI2_MISO` 输入），消除注释与宏错位。
  5. `tools/production/provision_wlink.bat`（P0/P2）：OpenOCD 路径改为单次 `flash erase_sector` + 两次 `flash write_image` + `verify_image`（避免二次 `program` 在 CH32V307RCT6/CH32V305CCT6 上整片误擦 Bootloader）；补齐 `wlink reset` 错误码检查与路径引号。
  6. `tools/XLinkStudio/Services/CodeGenerator.cs`（P1）：补全 `FTDI_SWAP_PORT_AB`、`BOARD_PROFILE` 与 `SWD_SPI_DUAL_WIRE` 的 CMake 宏注入，避免重新生成覆盖配置。
