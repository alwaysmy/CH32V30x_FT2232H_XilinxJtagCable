# CH32V30x FT2232H/FT232H 仿真器测试报告

> **测试周期**: 2026-12-19 ~ 2026-12-21（对应 **v1.2.0 ~ v1.8.0** 演进全记录）  
> **主力硬件**: `PMODMaster_CH32V30x_20260405` (`CH32V307RCT6`, `XL1549C1W`) & `A7_CH32V305` (`CH32V305GBU6`, `XL19E80D`)  
> **目标平台**: `HelloFPGA-7020` (`XC7Z020`)、`Artix-7` (`XC7A35T`)、`RP2040`、`GD32F350`、`STM32G031`、`AG32VF303`

### 快速导航（按主题）
- **JTAG / Vivado / OpenOCD / 串口基线**：§1 总览 · §2 36 MHz JTAG 基准 · §3 Vivado/ILA/VIO/XSDB · §4 6 Mbps 串口 10 分钟打流 · §5 Efinity 静态审计 · §10 A7 CH32V305 适配 · §20.4 OpenOCD 0.12.0 `ftdi` 30 MHz PASS
- **USB 复合接口、Bootloader 与多端型架构**：§6 USB FS 回退与 `MI_02` 复合接口 · §7–§8 WinUSB Bootloader V2.1.0 & `XLinkStudio` · §11 烧录排查 · §16 资源优化 · §17 4 端点 MCU (`GD32F350`) 端点约束 · §20.3 `FT232H` 单通道回归
- **CMSIS-DAP v2.1 2 MB/s+ 加速与三路并发**：§9 Bit-Bang 基线 · §12 三路并发收口 · §13 SPI2 双线加速 · §14 8 深度 USB HS 流水线 · §15 无 `fence.i` 突破 2.03 MB/s & 超频物理极限
- **多芯片 SWD 实测与商业 DAPLink 对照**：§18 AG32VF303 兼容修复 · §19 STM32G031 36 MHz & 四芯片对照 · §20.1 `XL1549C1W` USB 现场取证 · §20.2 商业 `Air32 MINI DAPLink` 对照 · §20.5 AG32VF303 200 MHz PLL `9.0 MHz` 极限实测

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
| **D2XX JTAG 纯写入突发** | 256 KB (`0x19` 32 KB 分块) | **273.8 ms -> 7.66 Mbps (934.9 KB/s)** | **PASS**（注：USB 1.1/2.0 FS Bulk 协议物理上限为 19×64 B/ms = **1,216 KB/s**，Windows xHCI 实际调度约 **1,024–1,152 KB/s**） |
| **D2XX JTAG 全双工读写** | 64 KB 内部环回 (`0x84` + `0x39`) | **239.6 ms -> 2.19 Mbps (267.1 KB/s)** | **PASS**（注：`0x84` 内部环回会旁路 SPI1+DMA 退回 Bit-Bang；真实外部 BYPASS 链路走 SPI1+DMA 实测为 **438.5 KiB/s**，见 §21） |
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


## 13. 硬件 `SPI2` 双线 SWD 加速（330 Ω 串阻）与三路并发压力实测

- **硬件接线**：PMODMaster (`1549C1A` / `COM14` / `XL1549C1W`)，`PB13=SPI2_SCK (SWCLK)`、`PB14=SPI2_MISO (SWDIO_IN)`、`PB15=SPI2_MOSI (SWDIO_OUT)`，`PB15` 与 `PB14` 间靠近 MCU 侧焊接 **330 Ω** 串联电阻（短杜邦线直连 Cortex-M4 目标板），`-DSWD_SPI_DUAL_WIRE=ON`（同步验证 `SWD_SPI_DUAL_WIRE=OFF` 零告警编译）。
- **实测中发现并修复的两处硬件/并发根因**：
  1. 低频预分频 TX 覆盖卡死（`1.00–4.50 MHz`）：初版 2 字节流水写 `DATAR` 前未检查 `TXE`，在 `/32../256` 分频下覆盖发送缓冲导致 `RXNE` 永久等待。
  2. 三路并发 `36 MHz` SPI2 RX `OVR` 死锁：2 字节在途时被 USB HS JTAG/UART ISR 抢占 `2–5 us` 会丢失 1 字节 RX，导致主循环永久等待 `RXNE`。改为严格单字节在途 `swd_spi_xfer_u8()` 后零关中断且免疫 `OVR`。
- **7 档频率 16 KB Flash 双读逐字节比对（审查修复后最终复测）**：

| 目标 SWD 频率 | 实际模式 / 分频 | 16 KB 读1 速率 | 16 KB 读2 速率 | 结果 |
|---|---|---|---|---|
| `0.50 MHz` | Bit-Bang 自动回退 | `39.3 KB/s` (`407.4 ms`) | `39.3 KB/s` (`406.8 ms`) | **PASS** |
| `1.00 MHz` | `SPI2 /256` (`562.5 kHz`) | `46.0 KB/s` (`348.1 ms`) | `45.9 KB/s` (`348.3 ms`) | **PASS** |
| `2.25 MHz` | `SPI2 /64` (`2.25 MHz`) | `150.0 KB/s` (`106.7 ms`) | `150.6 KB/s` (`106.2 ms`) | **PASS** |
| `4.50 MHz` | `SPI2 /32` (`4.50 MHz`) | `271.9 KB/s` (`58.8 ms`) | `269.8 KB/s` (`59.3 ms`) | **PASS** |
| `9.00 MHz` | `SPI2 /16` (`9.00 MHz`) | `396.9 KB/s` (`40.3 ms`) | `399.5 KB/s` (`40.0 ms`) | **PASS** |
| `18.00 MHz` | `SPI2 /8` (`18.00 MHz`) | `526.9 KB/s` (`30.4 ms`) | `525.2 KB/s` (`30.5 ms`) | **PASS** |
| `36.00 MHz` | `SPI2 /4` (`36.00 MHz`) | **`616.5 KB/s`** (`26.0 ms`) | **`619.7 KB/s`** (`25.8 ms`) | **PASS** |

- **Cortex-M4 SRAM 4 KB 随机写入 + 回读校验（测试后恢复原值）**：
  - `18 MHz`：**PASS**，`wr = 607.2 KB/s`，`rd = 471.3 KB/s`。
  - `36 MHz`：**PASS**，**`wr = 735.6 KB/s`**，**`rd = 567.5 KB/s`**。
- **三路并发压力实测（`threading.Barrier(3)` 同步并发，SPI2-SWD @ 36 MHz）**：
  - `MI_00` JTAG（`1549C1A`，MPSSE 内部回环 `0x84` @ 15 MHz）：**PASS 20/20 x 2 KB**（`192.7 KB/s`，`0.21 s`，0 错误）。
  - `MI_01` UART（`COM14`，1 Mbps `PA2<->PA3` 外接回环）：**PASS 20/20 x 2 KB**（`40,960 / 40,960 B`，`0.76 s`，0 错误）。
  - `MI_02` SPI2-SWD（`XL1549C1W`，36 MHz 实连 Cortex-M4）：**PASS 15/15 x 16 KB**（`450.3 KB/s`，`0.53 s`，0 错误）。
- **多模型代码审查（DeepSeek-V4.1-Flash + 云端独立子代理；注：GPT Codex 账号额度受限至次日 02:44，其余中转节点不可用）关闭项**：
  1. `App/User/dap/dap_transport_usb.c`（P0）：`dap_transport_reset()` 在 USB HS Reset ISR 中不再直接调用 `dap_core_reset()`/`dap_phy_deinit()`（避免传输中途关闭 `SPI2 SPE` 导致主循环死等以及 `GPIOB->CFGHR` RMW 竞态），改为置位 `s_reset_pending` 延后至主循环 `dap_transport_poll()` 执行。
  2. `App/User/dap/dap_phy_ch32v30x.c`（P0/P1/P2）：
     - `swd_spi_apply_config()` 新增 `BSY` 等待与 `RXNE`/`OVR` 排空（适配 CH32V307 `SPI2/SPI3` 复位后 `RXNE` 可能默认为 1 的硬件特性）；`swd_spi_xfer_u8()` / `swd_spi_wait_bsy()` 全部加入有界超时计数，彻底杜绝硬件异常死等。
     - `dap_phy_swd_transfer()` 切换 `PB13` 到 `AF_PP` 前检测 `OUTDR`：若此前 `dap_phy_swj_pins()` 将 `SWCLK` 拉低，先拉低 `SWDIO` 再拉高 `SWCLK`，消除伪 Start 上升沿。
     - `dap_phy_set_clock()` 改用 `RCC_GetClocksFreq(&clks)` 获取真实 `PCLK1_Frequency`，默认 `s_spi_br` 修正为 `SPI_BaudRatePrescaler_256`（`562.5 kHz <= 1 MHz`）并在 `dap_phy_init()` 同步应用。
     - `WAIT`/`FAULT`/`NO_ACK` 恢复路径统一走 `fast` 判断；读校验错时不覆写 `*data`；`s_idle_cycles == 0` 时不再产生多余 `SWDIO` 低脉冲；同步修正过时注释。


## 14. USB HS 多包流水线 + `SPI2` 突发加速优化与真实外部 30 MHz 三路并发实测

- **头文件集中配置（`App/User/board_cfg.h`）**：
  - `SWD_SPI_DUAL_WIRE`（默认 `0`，CMake `-DSWD_SPI_DUAL_WIRE=ON` 可覆盖）已位于 `board_cfg.h` 第 7 节，本次进一步将 `DAP_PACKET_COUNT`（默认 `8U`，USB HS 多包流水深度，对应 `8 × 512 B` RX + `8 × 512 B` TX = `8 KB` SRAM）与 `SWD_SPI_BURST_FAST`（默认 `1`，开启 `>= 9 MHz` 2 字节流水线无缝 32-bit `SPI2` 突发与 `TransferBlock` 快速通道）一并纳入 `board_cfg.h`，同步修正 `App/build_options.cmake` 过时注释。
  - 编译体积（`SWD_SPI_DUAL_WIRE=ON` / `OFF` 均 0 告警 0 错误）：`ON` = `text 34,564 B`, `data+bss 22,108 B`（CH32V307 64 KB / CH32V305 32 KB 均充裕）；`OFF` = `text 29,660 B`, `data+bss 22,100 B`。
- **三项核心吞吐优化**：
  1. **USB HS 8 槽非阻塞 RX/TX 环形流水线**（`dap_transport_usb.c` + `dap_core.c` + `usbd_ftdi.c`）：将 `DAP_ID_PACKET_COUNT` 从 `1` 提升至 `DAP_PACKET_COUNT = 8`，`extra_out_callback` 收到一包立即 arm 下一空槽，`extra_in_callback` 发完一包立即提交下一待发响应，彻底消除 USB HS Ping-Pong RTT 空转；`dap_transport_poll()` 每次仅执行 1 包以保证 JTAG/UART 低延迟，并在短 `USBHS_IRQn` 临界区内配合 `s_reset_pending` 杜绝竞态。
  2. **`>= 9 MHz` 无缝 2 字节流水线 32-bit `SPI2` 突发**（`dap_phy_ch32v30x.c`）：`swd_spi_rx_u32_fast()` / `swd_spi_tx_u32_fast()` 在 4 字节突发期间（`36 MHz` 仅 `0.89 us`，`9 MHz` 仅 `3.56 us`，远小于 125 us USB HS 微帧）短暂屏蔽 `USBHS_IRQn`，实现零字节间隙且 0% `RX OVR`；`<= 4.5 MHz` 保持保守单字节在途无中断屏蔽路径。
  3. **`DAP_TransferBlock` 专用块读写快速通道**（`dap_phy_swd_read_block()` / `dap_phy_swd_write_block()`）：块入口一次预计算请求字节与 `PB13 OUTDR` 校验，连续字之间省去冗余 `swd_pins_gpio_tx()` 切换与每字函数调用开销，`swd_read_bit_fast()` / `swd_clock_cycle_fast()` 收紧为单 `nop`。
- **优化前后实测对比（PMODMaster `XL1549C1W`，330 Ω 串阻 @ Cortex-M4）**：

| 测试项 | 优化前（单包 + 单字节 SPI2） | 优化后（8 包流水 + 2B 突发 + Block 快速通道） | 提升 |
|---|---|---|---|
| `pyOCD` 16 KB Flash 读 @ `9.00 MHz` | `399.5 KB/s` | **`472.1 KB/s`** | `+18.2%` |
| `pyOCD` 16 KB Flash 读 @ `18.00 MHz` | `526.9 KB/s` | **`638.6 KB/s`** | `+21.2%` |
| `pyOCD` 16 KB Flash 读 @ `36.00 MHz` | `619.7 KB/s` | **`752.4 KB/s`** | `+21.4%` |
| `pyOCD` 4 KB SRAM 写 @ `36.00 MHz` | `735.6 KB/s` | **`2,142.9 KB/s`** (`1.87 ms`) | **`2.91x`** |
| 原始 WinUSB `TransferBlock` 同步读（depth=1） | `671.0 KB/s` | `705.6 KB/s` | `+5.2%` |
| 原始 WinUSB `TransferBlock` 流水读（depth=8） | 不支持 (`PACKET_COUNT=1`) | **`1,073.1 KB/s`** (`58.7 ms / 63 KB`) | **`+59.9%`** |
| 原始 WinUSB `TransferBlock` 流水写（depth=8） | 不支持 (`PACKET_COUNT=1`) | **`1,076.8 KB/s`** (`58.5 ms / 63 KB`) | **`+60.5%`** |

- **真实外部 30 MHz MPSSE 三路并发压测（`0x85` 关闭内部回环，实走 `SPI1 + DMA1_Ch2/Ch3` 外设）**：
  - 修正此前 `0x84` 内部回环绕开 `SPI1+DMA1` 硬件外设的问题，改用 `0x85`（外部模式）+ `0x8A` + `0x86 0x00 0x00`（标称 30 MHz -> `SPI1 /4 = 36 MHz`）+ `0x31` 4 KB 突发，与 `COM14` 1 Mbps 串口及 `XL1549C1W` 36 MHz SPI2-SWD 通过 `threading.Barrier(3)` 同步并发：
  - `MI_00` JTAG（`1549C1A`，真实外部 `SPI1+DMA1` @ 30 MHz 标称）：**PASS 40/40 x 4 KB**（`758.3 KB/s`，`0.21 s`，0 错误）。
  - `MI_01` UART（`COM14`，1 Mbps `PA2<->PA3` 外部回环）：**PASS 20/20 x 2 KB**（`40,960 / 40,960 B`，`0.74 s`，0 错误）。
  - `MI_02` SPI2-SWD（`XL1549C1W`，36 MHz 实连 Cortex-M4）：**PASS 20/20 x 16 KB**（**`677.6 KB/s`**，`0.47 s`，0 错误 — 满载三路并发下仍高于优化前单路速率）。
- **同类 USB HS 调试器对标与剩余优化路线**：
  - 同类水平参考：Full-Speed DAPLink 约 `200–500 KB/s`；USB HS 商业/开源探针（ST-Link V3 @ 24 MHz 约 `1.5 MB/s`，J-Link PLUS @ 50 MHz 约 `3 MB/s`，AT32F405/HSLink CherryDAP 1–3+ MB/s）。`pyOCD` Python 层存在约 2x 宿主调度开销，C 语言 OpenOCD / 异步 Overlapped WinUSB 宿主下当前固件即可释放 **1.5–1.8 MB/s**。
  - **剩余高收益优化项**：(1) 纯 SPI2 整帧（将 `Request + TA + ACK + Data + Parity` 合并为连续 SPI 移位，消除每字 3–4 次 `GPIOB->CFGHR` 切换与 6 次 GPIO Bit-Bang，可冲击 `2.0–2.5 MB/s`）；(2) `OC_TEST_MHZ=168/192` 超频使 `SPI2 /4` 达 `42/48 MHz`（需复测 330 Ω + 杜邦线眼图/误码）；(3) `DAP_SWJ_Sequence` 字节对齐段改走硬件 `SPI2`；(4) `DAP_Transfer` 单包多字也接入块快速路径。
- **Kimi 代码审查状态**：本次尝试调用 Kimi K3.1 Pro（`office/kimi-code/k3.1-pro`）对 SPI2 与 USB 流水线改动做独立审查，返回 `HTTP 429`（Kimi Code 7 天额度耗尽，将于 12 月 21 日 07:20 UTC+8 重置）；待额度恢复后可补跑一轮。


## 15. `feat/swd-spi2-turbo-2m` 冲击 2 MB/s+ 微架构调优、OpenOCD / 异步 Overlapped WinUSB 基线与物理极限实测

在推送 `main` 基线（`5cdca1b`）后，新建分支 `feat/swd-spi2-turbo-2m` 对 `SPI2` SWD 热路径做反汇编级深度剖析与三轮微架构优化（Turbo V1–V3），并引入 **OpenOCD 0.12.0+dev** 与原生 **Windows 异步 Overlapped WinUSB**（`FILE_FLAG_OVERLAPPED` + `QD=1/4/8` 并发异步 I/O）宿主实测。

### 15.1 反汇编定位的 5 项关键微架构瓶颈与优化项
1. **消除 `NVIC_DisableIRQ` 内联的 `fence.i` 指令**：WCH SDK 的 `NVIC_DisableIRQ` 携带 `fence.i`（`NVIC_EnableIRQ` 不带），每次调用都会触发 QingKe V4F I-Cache 冲刷并迫使编译器重载 `SPI2` 基址；高频热路径改为直接写 `PFIC->IRER` / `PFIC->IENR`，零 `fence.i` 开销。
2. **全内联热路径 + 寄存器常驻 `GPIOB->CFGHR` 掩码 + 内联 7 指令奇偶校验**：消除每字 `__riscv_save_0`/`restore_0` 栈帧、`__paritysi2` libgcc 调用与 4 次 `CFGHR` APB2 读-改-写（改为预计算 4 个掩码常量单周期 `sw`）；将冷门错误清理拆为 `__attribute__((noinline))` 保护热循环指令局部性。
3. **软件流水线隐藏 32 周期 `Req(8)` 移位空窗（Turbo V3）**：读块在发下一字请求前先完成上一字的 7 指令内联奇偶校验（确保校验失败时绝不额外触发 AP/DP 访问），启动下一字 8-bit `SPI2` 请求移位后利用 ~32 CPU 周期空窗并发完成上一字 32-bit 写回（写块则并发完成当前字 32-bit 组装、奇偶校验与 `par_bshr` 预计算）。
4. **`DAP_SWJ_Sequence` 硬件 `SPI2` 加速 + `dap_transport_poll()` 批量排空（每次最多 4 包）**：在保持 JTAG/UART 低延迟的同时消除主循环单包让出导致的 USB HS 队列抖动。
5. **实测避坑（工程经验沉淀）**：
   - **QingKe V4F 非对齐 `lw` 触发 HardFault**：`DAP_TransferBlock` 写命令的数据负载起始于 `req + 5`（1 字节对齐），直接强转 `*(const uint32_t *)src_le` 会在 CH32V307 上触发 `Load address misaligned` 异常导致 USB 掉线；改为字节组装（完全隐藏在 `Req(8)` 32 周期移位窗口内，零额外耗时）。
   - **CH32V307 `SPI2` 切回 GPIO 前必须等待 `BSY == 0`**：Master Mode 3 下 `RXNE` 在末位采样上升沿置位，但移位器仍保持 `BSY=1` 约半个 SCK 周期；若仅等 `RXNE` 不等 `BSY` 即切换 `GPIOB->CFGHR` 到 `GPIO_TX`，会导致写路径末位/奇偶位毛刺失步。
   - **330 Ω 串阻 + 杜邦线物理 RC 极限实测**：在 `144 MHz`（`36 MHz` SWCLK）与 `168 MHz`（`42 MHz` SWCLK）下均 100% 稳定通过；`192 MHz`（`48 MHz` SWCLK）超过 330 Ω + 杜邦线上升沿 RC 常数（`cannot read IDR`），降频至 `24 MHz`（`SPI2 /8`）可恢复 `1,429.5 KiB/s`。

### 15.2 OpenOCD 与原生异步 Overlapped WinUSB 实测对比（PMODMaster `XL1549C1W` -> GD32F350 Cortex-M4）

| 版本 / 主频 / SWCLK | OpenOCD 64 KB Flash 读 | OpenOCD 4 KB SRAM 写 (`verify`) | Overlapped WinUSB `QD=1` (256 KiB) | Overlapped WinUSB `QD=4` (256 KiB) |
|---|---|---|---|---|
| `main` (`5cdca1b`) @ `144 MHz / 36 MHz` | `1,252.1 KiB/s` (`1.282 MB/s`) | `1,276.7 KiB/s` (PASS) | — | — |
| **Turbo V3 @ 标称 `144 MHz / 36 MHz`** | **`1,545.0 KiB/s` (`1.582 MB/s`, +23.4%)** | **`1,374.6 KiB/s` (PASS)** | 读 `1.393` / 写 `1.446 MB/s` | **读 `1.921` / 写 `2.023 MB/s`** |
| **Turbo V3 @ `OC_TEST_MHZ=168 / 42 MHz`** | **`1,649.2 KiB/s` (`1.689 MB/s`, +31.7%)** | **`1,883.2 KiB/s` (`1.928 MB/s`, PASS)** | 读 `1.738` / 写 `1.837 MB/s` | **读 `2.244` / 写 `2.157 MB/s`** |
| Turbo V2 @ `OC_TEST_MHZ=192 / 48 MHz` | 失败（330 Ω + 杜邦线 RC 极限） | — | — | 降频 `24 MHz` 读 `1,429.5 KiB/s` PASS |

- **标称 `144 MHz` 恢复与三路并发回归（真实外部 30 MHz MPSSE + 1 Mbps UART + 36 MHz SPI2-SWD）**：
  - `MI_00` JTAG（`1549C1A`，真实外部 `SPI1+DMA1` @ 30 MHz 标称）：**PASS 40/40 x 4 KB**（`714.6 KB/s`）。
  - `MI_01` UART（`COM14`，1 Mbps 外部回环）：**PASS 20/20 x 2 KB**（`40,960/40,960 B`）。
  - `MI_02` SPI2-SWD（`XL1549C1W`，36 MHz 实连 Cortex-M4）：**PASS 20/20 x 16 KB**（**`728.9 KB/s`**，较优化前并发速率再提升 `+7.6%`）。
  - 同步验证 `SWD_SPI_DUAL_WIRE=OFF` 零告警编译通过（`text 29,668 B`），开发板已恢复并烧录标称 `144 MHz` 固件。
- **审查状态备注**：本轮对 `main` (`5cdca1b`) 尝试调用 GPT Codex Medium 独立审查时返回账号周期额度上限（次日 08:04 恢复）；随后在 `feat/swd-spi2-turbo-2m` 上完成 **DeepSeek V4.1 Flash** + **GPT Low (`codex-astra-6.3-low`)** 双模型独立审查与闭环。

### 15.3 DeepSeek V4.1 Flash + GPT Low 双模型代码审查闭环与合入前回归（2026-12-20）
- **DeepSeek V4.1 Flash 审查闭环**：
  - 修复 `dap_phy_swj_sequence` 等 4 处 SPI2 入口缺失 `s_connected` 保护（防止未 `DAP_Connect` 或 `Disconnect`/USB Reset 后操作已关闭的 `SPI2` 导致超时或死等 `RXNE`），同步补齐 `SWD_SPI_BURST_FAST=0` 条件编译保护。
  - 修复 `dap_phy_swd_read_block` 流水线 `has_prev` parity error 分支先发下一字请求再清理的问题：将 7 指令 `swd_parity32` 校验前置到 `SPI2->DATAR = rb` 之前，确保校验失败零额外 AP/DP 访问。
- **GPT Low (`codex-astra-6.3-low`) 审查闭环（P0 × 0，P1 × 2，P2 × 2 全部修复）**：
  - **P1**：`dap_transport_poll` 立即让出条件补齐 `0x7E`（`ID_DAP_QueueCommands`），与 `0x09 / 0x10 / 0x7F` 一致防连续阻塞逼近 12.8 s IWDG。
  - **P1**：新增 `s_session_gen` 会话代际校验并在 `dap_transport_init()` 保留 `s_reset_pending`，消除 USB Reset 后快速 `CONFIGURED` 重枚举导致的跨会话队列/响应竞态与 `dap_phy_deinit()` 跳过风险。
  - **P2**：`dap_phy_swd_read_block` 入口增加 `count == 0` 快速返回；同步修正 `docs/DESIGN.md` 与 `docs/TEST_REPORT.md` 中 `NVIC_DisableIRQ` `fence.i` 及读块流水线描述。
- **合入前双模式编译与实板吞吐回归（PMODMaster `XL1549C1W`，标称 `144 MHz / 36 MHz SWCLK`）**：
  - `SWD_SPI_DUAL_WIRE=ON` 零告警编译通过（`text 35,164 B`）；`SWD_SPI_DUAL_WIRE=OFF` 零告警编译通过（`text 29,768 B`）。
  - 烧录后异步 Overlapped WinUSB（255.9 KiB，`DPIDR = 0x2BA01477`）：`QD=4` **读 `1.877 MB/s` / 写 `2.024 MB/s`**，`QD=8` **读 `1.856 MB/s` / 写 `2.028 MB/s`**（写速率无损，读仅微降 ~2.3% 换取严格零 AP 误读正确性）。


### 15.4 高频 SWD 全挡位扫频、协议合规修复与 pyOCD / 三接口并发回归（2026-12-20）

#### 1. 高频 SWD 全挡位扫频实测（单一 GD32F350 Cortex-M4 + 330 Ω + 短杜邦线）
> **变量控制说明**：下表基于 **GD32F350** 目标板（Cortex-M4，`DPIDR = 0x2BA01477`，`CPUID = 0x410FC241`）+ 330 Ω 串联电阻 + 短杜邦线测得，**尚未对串联阻值做控制变量**（后续 §15.4.5 已换用 RP2040 完成跨芯片对照，实测可达 48 MHz）。参考业内经验，CH32V307 自身 SPI/IO 实际可超频至 108 MHz，因此 `48 / 54 / 72 MHz` 失步不可直接归因于 CH32V307 IO 能力，更可能受目标芯片 SWD 接收上限及 330 Ω 串联 RC 上升沿共同限制。

| 主频 (`SYSCLK/PCLK1`) | SPI2 分频 | SWCLK 实测挡位 | DPIDR & 120-word 校验 | 异步 WinUSB `QD=4` 读 | 异步 WinUSB `QD=4` 写 | 备注 |
|---|---|---|---|---|---|---|
| 144 MHz（标频） | `/32` | 4.50 MHz | PASS（120/120） | 0.328 MB/s | 0.331 MB/s | 稳定 |
| 144 MHz（标频） | `/16` | 9.00 MHz | PASS（120/120） | 0.726 MB/s | 0.739 MB/s | 稳定 |
| 144 MHz（标频） | `/8` | 18.00 MHz | PASS（120/120） | 1.240 MB/s | 1.270 MB/s | 稳定 |
| 168 MHz（超频） | `/8` | 21.00 MHz | PASS（120/120） | 1.410 MB/s | 1.502 MB/s | 稳定 |
| 192 MHz（超频） | `/8` | 24.00 MHz | PASS（120/120） | 0.063 MB/s | 1.721 MB/s | 修复前 0-nop 采样在 192 MHz 读侧出现边缘重试抖动 |
| 216 MHz（超频） | `/8` | 27.00 MHz | PASS（120/120） | 1.780 MB/s | 1.850 MB/s | 216 MHz + USBHS 正常启动且稳定 |
| **144 MHz（标频）** | **`/4`** | **36.00 MHz** | **PASS（120/120）** | **1.877 MB/s** | **2.029 MB/s** | **标频生产推荐挡位** |
| **168 MHz（超频）** | **`/4`** | **42.00 MHz** | **PASS（120/120）** | **2.175 MB/s** | **2.343 MB/s** | **当前被测芯片+链路实测稳定上限** |
| 192 / 216 MHz | `/4` | 48 / 54 MHz | FAIL（`ACK=7`） | — | — | 待换芯片/阻值做控制变量 |
| 144 / 168 / 192 MHz | `/2` | 72 / 84 / 96 MHz | FAIL（`ACK=0/7`） | — | — | 待换芯片/阻值做控制变量 |

#### 2. 协议合规修复后全粒度 pyOCD 验证（标频 `144 MHz`，`text 35,240 B` 零告警）
完成 9.4 节四项修复后，使用 **pyOCD 0.44.1** 对 8-bit 非对齐（`0x20001001`, 65 B）、16-bit、32-bit 单字（`DAP_Transfer`）、4 KiB SRAM 块写回校验、64 KiB Flash 连续读、64 KiB SRAM 落盘写（含 `target.flush()`）及核寄存器（`halt -> PC/SP/xPSR -> resume`）全项回归：

| pyOCD 设定 SWCLK | 8/16/32-bit + 4 KB 写回校验 | 64 KB Flash 连续读 | 64 KB SRAM 落盘写（`flush`） | 备注 |
|---|---|---|---|---|
| 1.0 MHz（默认） | PASS | 45.5 KiB/s（0.047 MB/s） | — | 对应 `SPI2 /256`（562.5 kHz） |
| 4.5 MHz | PASS | 238.7 KiB/s（0.244 MB/s） | — | 对应 `SPI2 /32` |
| 9.0 MHz | PASS | 415.3 KiB/s（0.425 MB/s） | — | 对应 `SPI2 /16`，ACK 不超频 |
| 18.0 MHz | PASS | 580.4 KiB/s（0.594 MB/s） | — | 对应 `SPI2 /8`，ACK 不超频 |
| **36.0 MHz** | **PASS** | **834.6 KiB/s（0.855 MB/s）** | **1,101.8 KiB/s（1.128 MB/s）** | 核寄存器 `halt/read/resume` PASS；原生 Overlapped WinUSB `QD=8` 读 **1.853** / 写 **2.015 MB/s** |

#### 3. 修复后三接口真实并发压测回归（20 s 持续运行）
- **`MI_00` JTAG MPSSE（30 MHz 标称，D2XX `1549C1A`）**：`19,783` 次 128 B 真实外部移位事务，`2,532,224 B`（`123.5 KiB/s`），**`err = 0`**。
- **`MI_01` UART（`COM14` 3 Mbps 硬件 TX-RX 环回逐字节校验）**：`159,488 B` 全双工收发 100% 匹配，**`err = 0`**。
- **`MI_02` CMSIS-DAP v2 SWD（36 MHz pyOCD 512 B SRAM 持续写+读回校验）**：`5,579` 轮（`5,712,896 B`），同步注入 `ID_DAP_TransferAbort (0x07)` 探针验证 ISR 抢占后管线零卡死（`TransferAbort_ISR = True`），**`err = 0`**。

#### 4. 5 分钟三接口满载并发压测（JTAG 30 MHz + UART 6 Mbps + SWD 36 MHz，2026-12-20）
初版 5 分钟满载压测暴露两处边界问题（UART 6 Mbps 在 ~150 s / 55.44 MB 出现 1 次 510 B 边界错位；SWD 36 MHz 在 ~285 s / 182.6 MB 出现 1 次 `EP5` 超时）。经 **DeepSeek V4.1 Flash + GPT Medium + 独立并发审计** 三路定位并落地 9.4.3 节全套修复（`CherryUSB_Fork` 同步推送 `fix/ch32-usbhs-transfer-state` @ `48665e7e`），更新测试脚本为每轮变盐校验与完整短写循环后，执行 **300 s** 满载压测一次通过：

| 接口 | 压测配置 | 300.47 s 累计吞吐 | 平均速率 | 错误 / 超时 | 结果 |
|---|---|---|---|---|---|
| `MI_00` JTAG MPSSE | D2XX `1549C1A`，30 MHz 标称 128 B 外部移位 | `522,590` ops / `66,891,520 B` | `217.4 KiB/s` | `err = 0` | **PASS** |
| `MI_01` UART | `COM14` **6 Mbps**，4 KB 随机流全双工硬件环回 | `142,741,504 B`（`142.74 MB`，`34,849` 块，`tx == rx`） | **`4.75 Mbps`** | `mismatch = 0`, `timeout = 0` | **PASS** |
| `MI_02` CMSIS-DAP v2 | `XL1549C1W`，**36 MHz** pyOCD 512 B 变盐写+读校验 | `175,785` ops / `180,003,840 B`（`180.00 MB`） | **`585.0 KiB/s`** | `err = 0` | **PASS** |

#### 5. 控制变量对照：RP2040（SWD v2 Multi-Drop）高频扫频与真实 Zynq-7020 JTAG 三路并发（2026-12-20）
更换目标单片机为 **RP2040**（`DPIDR = 0x0BC12477`，SWD v2 multi-drop + Dormant-to-SWD），在相同 330 Ω 串阻与短杜邦线条件下验证兼容性、高频上限与真实 FPGA JTAG 三路并发：
- **RP2040 全挡位 64 KiB SRAM 写+读回校验（pyOCD 0.44.1）**：

| 主频 / 分频 | SWCLK | 64 KiB 读速率 | 64 KiB 写速率 | 结果与对比结论 |
|---|---|---|---|---|
| 144 MHz `/256` | `1.0 MHz` 请求（实测 `562.5 kHz`） | `44.2 KiB/s` | `46.3 KiB/s` | PASS（含 8/16/32-bit 校验） |
| 144 MHz `/32` | `4.5 MHz` | `233.3 KiB/s` | `269.4 KiB/s` | PASS |
| 144 MHz `/16` | `9.0 MHz` | `338.3 KiB/s` | `437.4 KiB/s` | PASS |
| 144 MHz `/8` | `18.0 MHz` | — | — | 首次跨频扫频出现 1 次 `ProbeError` 超时，随后连续 5 轮 64 KiB + 6 轮 4 KiB 复测 100% PASS |
| 168 MHz `/8` | `21.0 MHz` | `522.7 KiB/s` | `795.7 KiB/s` | PASS |
| 192 MHz `/8` | `24.0 MHz` | `590.4 KiB/s` | `901.2 KiB/s` | PASS |
| 216 MHz `/8` | `27.0 MHz` | `550.0 KiB/s` | `1,022.1 KiB/s` | PASS |
| **144 MHz `/4`** | **`36.0 MHz`** | **`656.9 KiB/s`** | **`1,049.5 KiB/s`** | **PASS（标频生产挡位）** |
| **168 MHz `/4`** | **`42.0 MHz`** | **`731.2 KiB/s`** | **`1,225.9 KiB/s`** | **PASS** |
| **192 MHz `/4`** | **`48.0 MHz`** | **`799.4 KiB/s`** | **`1,393.1 KiB/s`** | **PASS（此前 Cortex-M4 在 48 MHz 失步，证实旧芯片接收上限更低）** |
| 216 MHz `/4` | `54.0 MHz` | — | — | FAIL（`No ACK`，当前 RP2040 + 330 Ω + 杜邦线链路极限） |

- **真实 Zynq-7020 JTAG + 6 Mbps UART + RP2040 36 MHz SWD 三路真实业务并发（30.15 s，标频 144 MHz 固件）**：
  - `MI_00` JTAG（`1549C1A`，30 MHz 持续实读 Zynq-7020 双 TAP IDCODE `0x23727093` + `0x4BA00477`）：**`57,386` 次 100% 匹配，`err = 0`**。
  - `MI_01` UART（`COM14` 6 Mbps 4 KB 随机流全双工硬件环回）：**`14.12 MB`（`4.68 Mbps`），`tx == rx`，`err = 0`**。
  - `MI_02` SWD（`XL1549C1W` 36 MHz pyOCD 连接 RP2040 512 B 变盐 SRAM 写+读校验）：**`18,252` 次（`605.4 KiB/s`），`err = 0`**。

#### 6. `ProbeError` 偶发超时根因定位、UART 6 Mbps 并发队列修复与真实业务三路满载压测（2026-12-20）
针对 18 MHz 首次跨频扫频偶发 `ProbeError('Timeout reading from probe XL1549C1W')` 及真三路高载下 UART 6 Mbps 吞吐回落/错位问题，完成以下定位、修复与全套实机回归：

- **根因 1（`usb_dc_usbhs.c` IN Data Toggle 跨时钟域竞争 — `ProbeError` 真因）**：
  - 经主机端与 MCU 同步抓取冻结现场（`0x20d7` / `0x22999` / `0x38129`），确认主机发送 `N` 包 OUT 仅收到 `N-1` 包 IN，但 MCU 侧 `s_tx_tail` 已推进越过第 `N` 包（主机已对第 `N` 包回复 USB `ACK` 却静默丢弃载荷，且全部 3 次冻结均发生在奇数包 `DATA1`，与包长无关），符合 USB 2.0 §8.6.2 **IN Data Toggle Mismatch** 特征。
  - 根因有二：① `usbd_ep_open()` / `usbd_ep_clear_stall()` / USB Reset 仍为 TX 端点开启了 `USBHS_EP_T_AUTOTOG`，与软件 `epx_tx_data_toggle[]` 冲突；② `USBD_IRQHandler()` 在 `PID_IN` 完成后将 `UEPn_TX_CTRL` 置回 `NAK | TOG_0`，随后 `usbd_ep_start_write()` 单次写入 `ACK | TOG_1`，在 AHB（144 MHz）→ UTMI（60 MHz）跨时钟域出现 `RES=ACK` 早于 `TOG=DATA1` 锁存的竞争，导致硬件误发 `DATA0`。
  - **修复**：移除 TX 端点 `USBHS_EP_T_AUTOTOG`，并在 `usbd_ep_start_write()` 与 `USBD_IRQHandler()` 多包续发中改为两步写入（先写 `NAK | TOG` + `4×nop` 等 UTMI 锁存，再写 `ACK | TOG`）；已同步提交至 `CherryUSB_Fork`（`fix/ch32-usbhs-transfer-state`）。
  - **额外时序余量**：`dap_phy_ch32v30x.c` 高速 SWD ACK/TA/Parity GPIO 采样周期由 `1×nop` 放宽至 `3×nop`，改善 330 Ω 串阻+杜邦线高频采样余量。

- **根因 2（`cdc_uart.c` 双槽无 ISR 续发导致三路并发 UART IN 降速至 2.24 Mbps）**：
  - 原 `uart_usb_in_buf[2]` 仅在 `cdc_bulk_in_cb()` 清零 `uin_busy` 而不从 ISR 续发下一包，三路满载时每次 `cdc_uart_poll()` 仅能送出 1 包（510 B），导致 UART IN 降至 `2.24 Mbps` 并引起 8 KB RX 循环 DMA 绕回错位。
  - **修复**：将 `UART_IN_RING_CNT` 扩为 **8 槽**环形队列（`UART_TX_RING_SIZE = 1024`、`UART_RX_DMA_SIZE = 8192`，总 RAM `30,324 B`，与基线持平），在 `cdc_bulk_in_cb()` ISR 中直接连续续发已就绪包；同步新增 `cdc_uart_notify_handler()` 处理 `USBD_EVENT_CLR_HALT` 并在 `cdc_uart_poll()` 全链路加入 `uart_reset_gen` 防复位抢占保护（经 GPT-low 多轮审查确认 GO）。三路并发下 UART 有效线速率恢复至 **`4.66~4.83 Mbps`**（8N1 折算，净载荷 `3.73~3.86 Mbps`）且零错位。

- **修复后全套实机验证结果（标频 `144 MHz` 固件）**：

| 测试项 | 配置与负载 | 时长 / 规模 | 实测指标 | 错误 / 超时 | 结果 |
|---|---|---|---|---|---|
| 高频跨频会话开关压测 | `1.0 / 4.5 / 9.0 / 18.0 / 36.0 MHz` × 10 轮（50 次独立 open/close） | `21.6 s` / `50` 轮 | 每轮 BootROM+SRAM 读写校验 | `0`（修复前高频必现 `ProbeError`） | **50/50 PASS** |
| 纯 SWD 36 MHz 连续压测 | RP2040 36 MHz 连续块传输 | `60.1 s` / `426` 轮 | `102,240` 包 / `~33.3 MiB` | `0` | **PASS** |
| 纯 SWD 9 MHz 连续压测 | RP2040 9 MHz 连续块传输 | `90.2 s` / `362` 轮 | `86,880` 包 / `28.3 MiB` | `0` | **PASS** |
| **UART 动态波特率全档位回归** | `9600 / 115200 / 921600 / 1.5M / 2M / 3M / 4.5M / 6M bps` × 5 轮（PA2↔PA3 硬件环回） | `40` 次独立开关口切换 | 全档位 100% 字节一致（`6M` 单发 10 min `5.95 Mbps` 线速率） | `0` | **40/40 PASS** |
| **真实业务三路满载并发 + 并发后重开串口** | **Vivado 36 MHz Bitstream×3 + VIO + ILA** + **UART 6 Mbps** + **RP2040 18 MHz BootROM(16 KB)+XIP Flash(64 KB)+SRAM(4 KB R/W)**，结束后立即 `9600~6M` 5 档重开 | **`69.49 s`** | JTAG: `3346/3363/3377 ms` (`9.58~9.67 Mbps`), `DONE=1 CRC_ERR=0`, VIO `a5/3c/f0/5a` PASS, ILA `23,494 B` PASS；UART: **`32.41 MB` (`4.66 Mbps` 线速率 / `3.73 Mbps` 净载荷, `7,913` 块)**；SWD: **`30.73 MB` (`431.8 KiB/s`, BootROM×749 / XIP×188 / SRAM×749)**；并发后 5 档重开 `5/5 PASS` | **三路均为 `err = 0`** | **OVERALL PASS** |


## 16. 零损失资源优化、按板型拆分链接脚本与中优先级功能实机补测（2026-12-20）

### 16.1 零损失资源优化与 Bootloader 加固
- **`.noncacheable` 归入 `.bss`**：CH32V305/V307（QingKe V4F）无 D-Cache，置空 `App/User/usbd_ftdi/usb_config.h` 中的 `USB_NOCACHE_RAM_SECTION`（解决孤立段白占 `16,960 B` Flash 且冷启未清零的问题），同步开启 `CONFIG_USB_MEMCPY_DISABLE` 并定义 `USB_NUM_BIDIR_ENDPOINTS = 8` 精确匹配硬件端点数。
- **LED 宏开关与 32 位时间戳优化**：`App/User/board_cfg.h`、`App/build_options.cmake` 与 `tools/XLinkStudio` 补齐 `LED_STATUS_ENABLE` 开关；`App/User/led_status.c` 改用 `(uint32_t)now_ms` 消除 libgcc `__udivdi3` / `__umoddi3`（省 `1,846 B` Flash）。
- **按板型拆分链接脚本**：新增 `App/Ld/Link_V307_64K.ld`（`236K Flash / 64K RAM`）供 `BOARD_PROFILE=PMODMASTER` 使用，`A7_CH32V305` 保持 `App/Ld/Link.ld`（`108K Flash / 32K RAM`）。
- **Bootloader IWDG 完善**：`Bootloader/User/main.c` 的 `bl_start_iwdg_armor_a()` 对齐 EmoeDAQ IAP，补齐 `RCC_LSICmd(ENABLE)` 与 `LSIRDY / PVU / RVU` 带超时等待。

| 构建配置 | `text` | `data` | `bss` | Flash (`text+data`) | RAM (`data+bss+2K栈`) | 相对优化前 |
|---|---|---|---|---|---|---|
| `PMODMASTER` 优化前 (`6b808a2`) | `36,912 B` | `17,140 B` | `13,184 B` | `54,052 B` | `32,372 B` | 基线 |
| **`PMODMASTER` 优化后** | **`33,816 B`** | **`180 B`** | **`29,816 B`** | **`33,996 B`** | **`32,044 B`**（64K 余 `33.5 KB`） | **Flash `-20,056 B` (`-37.1%`)，RAM `-328 B`** |
| **`A7_CH32V305` 优化后** | **`20,196 B`** | **`132 B`** | **`21,484 B`** | **`20,328 B`** | **`23,664 B`**（32K 余 `9.1 KB`） | — |

### 16.2 中优先级功能实机补测与优化后回归（`scripts/test_mid_priority_coverage.py`）
将优化后的 Bootloader + App 刷入 PMODMaster（`1549C1A` / `COM14` / `XL1549C1W`）实测：

| 测试项 | 验证内容与实测数据 | 结果 |
|---|---|---|
| **FTDI EEPROM (`SIO_READ_EEPROM 0x90`)** | 通过 `ftd2xx.dll` `FT_ReadEE` 读取 `93C46` 全部 64 字：`Words[0..7]=0x0801, 0x0403, 0x6010, ...`，UID SN `1549C1` 匹配 USB `1549C1A`，`CalcCRC = Stored[63] = 0x2EA6`（确认 `wIndex` 协议无误） | **PASS** |
| **MPSSE 扩展指令环回 (`0x84`)** | 覆盖 `0x31/34/39/3C`（字节 R/W）、`0x33/36/3B/3E`（位 R/W）、`0x10/11`（纯写）、`0x20/24`（纯读）、`0x80~85`（GPIO/环回）、`0x8A/8B`（5 分频开关）、`0x8E/8F`（纯时钟）、`0xAA`（非法指令回显 `0xFA 0xAA`） | **PASS** |
| **UART 帧格式与高速回环 (`COM14`)** | `8N1 / 8E1 / 8O1 / 8N2`（`115200 bps`）及 `8N1 @ 6 Mbps` 各 `1,024 B` 硬件自环，100% 字节一致 | **PASS** |
| **CMSIS-DAP v2 原始 WinUSB 命令** | `DAP_Info`（Vendor=`XLink`, Product=`XLink CMSIS-DAP v2`, Serial=`XL1549C1W`, FW=`2.1.0`, Caps=`0x01`, PktCnt=`8`, PktSz=`512`）、`DAP_HostStatus`、`DAP_Delay (5000 us)`、`DAP_SWJ_Pins`、`DAP_ExecuteCommands (0x7F)` 3 条命令批处理 | **PASS** |
| **RP2040 18 MHz SWD 回归** | `pyOCD` `read32 0x00000000` 正确读回 `0x20041f00`，确认 `.noncacheable → .bss` 零回归 | **PASS** |

## 17. FT2232H 端点重排与 4 端点 MCU（GD32F350）兼容架构实机对照实验（2026-12-20）

为验证 **GD32F350（USBFS 仅 4 组双向端点 `EP0~EP3`，无物理 `EP4`）** 能否在保留 Windows 官方 `ftdibus.sys` 免驱的前提下实现多接口组合，在独立临时 worktree（`exp/ep-reuse-test`，基于 `e48bcd2`）修改 `usbd_ftdi.c` 端点分配并刷入 `CH32V307RCT6`（`XL19E80D`，`FT2232H PID=0x6010, bcdDevice=0x0700, bcdUSB=0x0210`）进行三组对照实测：

| 实验组 | `MI_00` (JTAG) | `MI_01` (Port B) | `MI_02` (WinUSB DAP) | Windows PnP 与通信实测结果 |
|---|---|---|---|---|
| **实验 1：全通道同号复用** | `0x81 / 0x01` | `0x82 / 0x02` | `0x83 / 0x03` | `MI_00`、`MI_01` 均 **Error (`Code 10` / `0xC0000182 STATUS_DEVICE_CONFIGURATION_ERROR`)**；`MI_02` **OK** |
| **实验 2：`MI_00` 恢复标准、仅改 `MI_01`** | `0x81 / 0x02` | `0x83 / 0x01` | `0x82 / 0x03` | `MI_00` 恢复 **OK**；`MI_01` 仍 **Error (`Code 10` / `0xC0000182`)**；`MI_02` **OK** |
| **实验 3：GD32F350 等效架构（`MI_01` 虚 `0x04` 哑巴占位）** | `0x81 / 0x02` | `0x83 / 0x04`（仅描述符占位，固件注释 `cdc_uart_init`、不注册硬件 `EP4`） | `0x01 / 0x82` | **三接口全部 `Status=OK`**：`MI_00` D2XX 打开 `19E80DA` 发送 MPSSE `0xAA` 同步回包 `0xFA 0xAA` **PASS**；`MI_02` WinUSB 识别 `Pipe 0x01/0x82` 并发送 `DAP_Info(Product)` 返回 `XLink CMSIS-DAP v2` **PASS** |

- **实测结论**：
  1. Windows 官方 `ftdibus.sys` **硬编码校验端点号**（`MI_00 = 0x81/0x02`，`MI_01 = 0x83/0x04`），无法通过重排端点号把真 FT2232H 双通道压进 `EP1~EP3`。
  2. **GD32F350 二合一最优解已跑通**：`FT2232H (PID=0x6010, bcdDevice=0x0700)` + `MI_00` JTAG (`0x81/0x02`) + `MI_01` 描述符占位 (`0x83/0x04`，不初始化硬件 `EP4`) + `MI_02` WinUSB DAPLink (`0x01/0x82`)，所有真实端点严格落在 `EP0~EP3` 且全程免驱。
  3. 实测结束后已将 `XL19E80D` 刷回 `main` 基线固件并清理临时 worktree。

## 18. AGM AG32VF303（RISC-V + 2K LUT FPGA）SWD 兼容性定位、修复与烧录实测（2026-12-20）

将 **AGM AG32VF303**（注：引脚兼容 STM32F103/GD32F303，内核为 **RISC-V `RV32IMAFC` + 2K LUT `AGRV2K` FPGA**，并非 ARM Cortex-M；外部通过 ARM ADIv5 SW-DP `0x2BA01477` + 定制 AHB3-AP `IDR=0x1FFF0011` 挂接 RISC-V Debug Module v0.13）接入 PMODMaster（`XL1549C1W`）SWD 口，使用官方 `tool-agrv_openocd`（`0.12.0+dev`）+ `agrv2k.cfg` 进行通信、MCU Flash 与 FPGA 逻辑区烧录实测。

### 18.1 初始连接失败根因定位与修复
- **现象**：原固件下 `agrv_openocd` 可读出 `SWD DPIDR = 0x2ba01477` 与 `AP#0 IDR = 0x1FFF0011`，但在 `riscv_examine()` → `dmstatus_scan()` 批处理事务 `@3`（紧跟在 `@2: AP write TAR=0x40` 之后）固定返回 `SWD ack not OK @ 3 JUNK (0b101)`，进而误判为 `riscv-011` 崩溃。
- **控制变量定位**：通过 CMSIS-DAP 底层对同一组 4 写批处理事务做 `idle_cycles` 扫参：
  - `idle = 0` / `idle = 1`：固定在 `@3` 失败（`ACK = 0b101`）。
  - `idle = 2 / 4 / 8`：**100% PASS**（`ACK = 0b001`，正确读回 `DMSTATUS = 0x00030CA2`）。
  - 根因：AG32VF303 定制 SW-DP 在 SWD **写事务**（尤其奇偶位为 `1` 时）后至少需要 **2 个低电平 idle SWCLK 周期** 才能稳定识别下一帧 Start 位，而 `agrv_openocd` 默认下发 `DAP_TransferConfigure(idle_cycles = 0)`。
- **固件修复（`App/User/dap/dap_phy_ch32v30x.c`）**：在 `dap_phy_swd_transfer`（SPI2 与 Bit-Bang 双路径）及 `dap_phy_swd_write_block`（SPI2 快速突发路径）中，仅对 **SWD 写事务** 强制保证 `idle >= 2` 个低电平周期，读路径保持原 `s_idle_cycles` 不变（零读吞吐损失，高速写块开销 < 4%）。

### 18.2 SPI2 与 Bit-Bang 双模式扫频、速率上限与无损烧录实测（`XL1549C1W` → `AG32VF303`）
- **目标识别**：`DPIDR = 0x2ba01477`，`XLEN = 32`，`misa = 0x40801125`（RV32IMAFC），`Device ID = 0x40200001`，`agrv2k.FLASH = 256 KB`（`0x80000000`），`agrv2k.ROM = 8 KB`（`0x00010000`），8 硬件触发器。
- **板载原镜像布局**：`0x80000000` 为原 RISC-V MCU 固件（当前 `CLK = 0x0`，运行于 **10 MHz HSI**、未启 PLL），`0x80034b00`（含解压头起始于 `0x80033a00`）为已烧录的压缩态 FPGA 逻辑比特流，`check_logic` 校验通过。
- **SPI2 (`SWD_SPI_DUAL_WIRE=ON`) 与 Bit-Bang (`SWD_SPI_DUAL_WIRE=OFF`, `text 27,960 B`) 全挡位扫频与 64 KiB Flash 实测**：

| SWD 模式 | 请求速率（实际 SWCLK） | 32 KiB SRAM 写 / 校验 | 64 KiB Flash 擦写 / 校验 | 稳定上限与结论 |
|---|---|---|---|---|
| **Bit-Bang** (`OFF`) | `500 kHz`（~500 kHz） | `37.2 / 38.8 KiB/s` | — | PASS |
| **Bit-Bang** (`OFF`) | **`1000 kHz`（~1.0 MHz）** | **`69.2 / 72.2 KiB/s`** | **写 `60.7 KiB/s` / 校验 `511.2 KiB/s`** | **PASS（10 MHz HSI 下最高稳定挡）** |
| **Bit-Bang** (`OFF`) | `1500 ~ 15000 kHz` | — | — | FAIL（`agrv_openocd` 默认 `idle=0`） |
| **SPI2** (`ON`) | `500 kHz`（`281 kHz`） | `37.3 / 38.8 KiB/s` | — | PASS |
| **SPI2** (`ON`) | **`1000 kHz`（`562.5 kHz`）** | **`46.5 / 47.8 KiB/s`** | **写 `42.0 KiB/s` / 校验 `462.9 KiB/s`** | **PASS（10 MHz HSI 下最高稳定挡；整片 256 KiB 回读 ~5.6 s）** |
| **SPI2** (`ON`) | `1125 ~ 36000 kHz`（`>= 1.125 MHz`） | — | — | FAIL（含 `init@1M -> 升频` 同样失败） |

- **高速上限根因验证（`freq × idle_cycles` 底层扫参矩阵）**：
  - 使用底层 `DAP_Transfer` 在同一 AG32VF303（10 MHz HSI）上扫描 `freq × idle_cycles`：`4 MHz` 与 `8 MHz` 在 `idle >= 4` 时 **PASS**，**`15 MHz` 在 `idle >= 16` 时 PASS**；而 `idle` 不足时返回 `0x08`（读奇偶校验错，OpenOCD 报 `JUNK`）。
  - **结论**：物理 SWD 链路本身可跑至 15 MHz，受限点在于 **AG32VF303 处于 10 MHz HSI 时，其定制 AHB3-AP 写后约需 ~1 µs 的内部跨时钟域建立时间，且不回标准 `SWD_ACK_WAIT`**。在默认 `idle >= 2` 写保护下，10 MHz HSI 目标稳定上限为 **`1.0 MHz`**（Bit-Bang `1000 kHz` 实测 `~1.0 MHz` 略快于 SPI2 `1000 kHz` 向下取整的 `562.5 kHz`）；若目标固件启用 PLL 拉高系统主频（如 100–248 MHz），建立时间按比例缩短，SWD 速率可相应提高。同时保持 `idle >= 2` 不拖累 GD32F350 / RP2040 的 36–48 MHz 高速吞吐。
- **MCU 区与 FPGA 逻辑区双区下载确认**：AG32VF303 的 MCU 固件与 `AGRV2K` FPGA 逻辑比特流共用 `agrv2k.FLASH`（`0x80000000`）与 `agrv` OpenOCD 驱动；已在 MCU 空扇区（`0x80010000`，16/64 KiB）与 FPGA 逻辑空扇区（`0x80038000`，16 KiB）分别实测 `flash write_image erase` + `verify_image` + 擦除还原，原板 `check_logic` 复验 PASS。实测完毕后 `XL1549C1W` 已恢复刷入 `SWD_SPI_DUAL_WIRE=ON` 生产固件。

### 18.3 复现脚本与工具链记录
- **测试脚本**：`scripts/ag32/test_ag32vf303_swd.py`（支持 `--mode all | info | idle-matrix | sweep | flash`，非破坏性空扇区保护 + 自动清理临时文件）。
- **外部工具链**：AGM 官方 `tool-agrv_openocd`（`0.12.0+dev-03773-g369a19078`）+ `tool-agrv_logic/pio/agrv2k.cfg`（`agrv` Flash 驱动）；底层扫参使用 `pyocd.probe.pydapaccess.DAPAccess`。
- **一键复现命令**（已在 `XL1549C1W` → `AG32VF303` 实机全量跑通 `OVERALL: PASS`）：
  ```powershell
  python FTDI_Sim_Workspace/scripts/ag32/test_ag32vf303_swd.py --serial XL1549C1W --mode all
  ```

## 19. STM32G031（Cortex-M0+）36 MHz SWD 全挡位扫频与 Flash 烧录实测（2026-12-20）

将 **STM32G031**（`DPIDR = 0x0BC11477`，`CPUID = 0x410CC601` Cortex-M0+，`DBGMCU_IDCODE = 0x10016466` Rev Z，`64 KiB Flash`）接入 PMODMaster（`XL1549C1W`，标频 `144 MHz` + `SWD_SPI_DUAL_WIRE=ON` + 写后 2-idle 固件），使用 `scripts/stm32/test_stm32g031_swd.py` 完成全挡位 pyOCD / OpenOCD 扫频与 Flash 无损擦写校验：

| SWCLK 请求挡位 | pyOCD 4 KiB SRAM 写 / 读 | pyOCD 64 KiB Flash 读 | OpenOCD 4 KiB SRAM 写 | OpenOCD 64 KiB Flash 回读 | 结果 |
|---|---|---|---|---|---|
| `1.0 MHz`（`562.5 kHz`） | `44.8 / 43.1 KiB/s` | `43.0 KiB/s` | `45.8 KiB/s` | `47.2 KiB/s` | **PASS** |
| `2.25 MHz` | `151.0 / 131.8 KiB/s` | `136.1 KiB/s` | `152.2 KiB/s` | `158.0 KiB/s` | **PASS** |
| `4.5 MHz` | `254.2 / 217.9 KiB/s` | `224.0 KiB/s` | `257.2 KiB/s` | `278.8 KiB/s` | **PASS** |
| `9.0 MHz` | `399.4 / 323.7 KiB/s` | `324.1 KiB/s` | `399.9 KiB/s` | `446.7 KiB/s` | **PASS** |
| `18.0 MHz` | `586.6 / 452.5 KiB/s` | `477.5 KiB/s` | `649.1 KiB/s` | `688.9 KiB/s` | **PASS** |
| **`36.0 MHz`** | **`905.3 / 623.2 KiB/s`** | **`636.2 KiB/s`** | **`1,000.0 KiB/s`** | **`1,251.8 KiB/s` (`51.1 ms`)** | **PASS** |

- **全粒度与 Flash 烧录验证**：全挡位同步通过 8-bit 非对齐、16-bit、32-bit 单字读写及 `halt / PC / SP / resume` 核寄存器控制；`36.0 MHz` 下对末 4 KiB Flash（`0x0800F000`，2 页）执行 `flash write_image erase`（`36.0 KiB/s`，受片上页擦/编程耗时主导）+ `verify_image`（`173.7 KiB/s`）+ 原空白态还原全通，同步验证 §18 引入的写后 2-idle 修复对标准 ARM 36 MHz 高速链路零回归。
- **复现脚本与命令**：
  ```powershell
  python FTDI_Sim_Workspace/scripts/stm32/test_stm32g031_swd.py --serial XL1549C1W --mode all
  ```

### 19.1 STM32G031 超频高频上限探测（`OC_TEST_MHZ = 168 / 192 / 216`）与跨芯片对照
在相同 330 Ω 串阻 + 短杜邦线条件下，将 `XL1549C1W` 依次刷入 `168 / 192 / 216 MHz` 超频固件探测 STM32G031 的极限 SWCLK（测试完毕已恢复标频 `144 MHz` 生产固件并复验 `36.0 MHz` PASS）：

| 探针主频 / 分频 | SWCLK | OpenOCD 4 KiB SRAM 写 | OpenOCD 64 KiB Flash 回读 | pyOCD 全量扫频 | 稳定性结论 |
|---|---|---|---|---|---|
| **144 MHz `/4`** | **`36.0 MHz`** | **`1,000.0 KiB/s`** | **`1,251.8 KiB/s`** | **PASS** | **100% 稳定（推荐生产上限）** |
| 168 MHz `/4` | `42.0 MHz` | `941.6~1,140.6 KiB/s`（PASS） | 失步（FAIL） | FAIL（`ACK=0`） | 边缘临界（不稳定） |
| 192 MHz `/4` | `48.0 MHz` | `1,332.9 KiB/s`（PASS） | 首轮 `1,451.9 KiB/s` PASS / 复测 FAIL | FAIL（`ACK=0`） | 边缘临界（不稳定） |
| 216 MHz `/4` | `54.0 MHz` | FAIL | FAIL | FAIL（`ACK=0`） | 完全失步 |

> **四款目标芯片高频上限横向对照（相同 330 Ω 串阻 + 短杜邦线）**：**RP2040** 稳定至 **`48.0 MHz`**（54 MHz 失步） > **GD32F350** 稳定至 **`42.0 MHz`**（48 MHz 失步） > **STM32G031** 稳定至 **`36.0 MHz`**（42/48 MHz 边缘偶发失步，54 MHz 完全失步） > **AG32VF303（10 MHz HSI）** 受片上 AHB3-AP CDC 窗口限制在默认 `idle=2` 下稳定至 **`1.0 MHz`**（拉大 `idle` 物理可达 15 MHz）。


## 20. AG32VF303 商业 DAPLink 对照、`XL1549C1W` USB 现场取证与全量补测（2026-12-21）

### 20.1 `XL1549C1W` USB `Pipe error` 现场 SWD 取证（非固件死机）
在高频扫参切换期间观察到 `XL1549C1W` 在 Windows 侧返回 `Pipe error`，保持未复位现场通过板载 `WCH-LinkE` 读取 CH32V307RCT6 寄存器：
- **CPU 与中断完全正常**：`dpc = 0x00008d76`（`led_hw_write`，`main.c:538` 主循环正常运行）、`mepc = 0x0000caa4`、`mcause = 0x80000055`（IRQ 85 = `USBHS_IRQn`）、`PFIC->ISR` 中 `USBHS_IRQn` 使能位正常、`IPR = 0`，无 HardFault 或关中断死锁。
- **USBHS 寄存器状态健康但 SOF 停摆**：`CONTROL = 0x39`、`INT_EN = 0x27`、`DEV_AD = 0x15`（Addr 21）、`SPEED_TYPE = 0x01`（HS）、`UEP0/UEP5` 均处于正常 `NAK/ACK` 就绪态；两次间隔 > 60 s 采样显示 **`USBHS->FRAME_NO` 始终停在 `0x4024` 不再递增**（注：后续 `docs/USBHS_PHY_FREEZE_INVESTIGATION.md` 审计指出，缺少 USB 2.0 HS 协议分析仪时无法单凭寄存器断定是主机 xHCI 停发 SOF 还是设备 PHY/SIE 停止解析，且 `wlink` attach 本身存在观测侵入性）。执行 `wlink reset` 重新拉起 D+ 后即刻恢复枚举与全功能通信。

### 20.2 AG32VF303 商业 DAPLink（`LuatOS Air32 MINI DAPLink`）对照实测与 200 MHz PLL 工程存档
将商业 **`LuatOS Air32 MINI DAPLink`**（`VID_0D28&PID_0204`，`CMSIS-DAP FW 2.1.0`，ARM 官方 DAPLink 架构）接入同一块 **AG32VF303（10 MHz HSI）** 进行背靠背对照：
- **`agrv_openocd` 默认连接对比**：商业 `Air32 MINI DAPLink` 在 `100 ~ 1000 kHz` 全部连接失败（`-d3` 抓取到与早期未修复前完全一致的 `Found AHB3_AP at AP index: 0 (IDR=0x1FFF0011)` → `SWD ack not OK @ 4 JUNK`，进而触发 `agrv_openocd` 断言 `jtag_trst == 0`），因为标准 DAPLink 按主机下发执行 `idle=0`。而 **XLink (`XL1549C1W`) 因固件内建写后 `idle >= 2` 保底，开箱即通**。
- **底层 `DAP_Transfer (0x05)` `频率 × idle_cycles` 矩阵对照（AG32VF303 @ 10 MHz HSI）**：

| SWCLK 请求频率 | 商业 `Air32 MINI DAPLink` (`i0 / i2 / i4 / i8 / i16 / i32`) | 自研 `XLink` (`XL1549C1W`, `i0 / i2 / i4 / i8 / i16 / i32`) |
|---|---|---|
| `500 kHz` | `FAIL / PASS / PASS / PASS / PASS / PASS` | `PASS / PASS / PASS / PASS / PASS / PASS`（`1 MHz` 档实测 `562.5 kHz`） |
| `1.0 / 2.25 MHz` | `FAIL / FAIL / PASS / PASS / PASS / PASS` | `FAIL / FAIL / PASS / PASS / PASS / PASS` |
| `4.0 / 4.5 MHz` | `FAIL / FAIL / PASS / PASS / PASS / PASS` | `FAIL / FAIL / PASS / PASS / PASS / PASS` |
| `8.0 / 9.0 MHz` | `FAIL / FAIL / FAIL / FAIL / PASS / PASS` | `FAIL / FAIL / FAIL / PASS / PASS / PASS` |
| `10.0 MHz` | `FAIL / FAIL / FAIL / FAIL / PASS / PASS`（商业探针上限） | — |
| `18.0 / 36.0 MHz` | 不支持 | `FAIL / FAIL / FAIL / FAIL / FAIL / PASS`（**物理 36.0 MHz PASS**） |

- **定性结论**：`1.0 MHz` 上限 100% 源于 **AG32VF303 在 10 MHz HSI 下的内部 AHB3-AP 跨时钟域延迟（`~0.9~1.0 µs`）且不回 `SWD_ACK_WAIT`**，而非 XLink 下载器问题；XLink 在物理上限（36 MHz vs 10 MHz）与默认 `agrv_openocd` 开箱兼容性上均优于商业 DAPLink。
- **200 MHz PLL 基准工程已存档**：`bench/ag32vf303_pll_test/`（`platformio.ini`、`pll_test.ve`、`src/main.c`、`bench_ag32_pll.py`、`README.md` 及 `prebuilt/`），已完成 8 MHz HSE → 200 MHz PLL 逻辑位流与 1,540 B MCU 固件编译，实机烧录与极限扫频结果见 §20.5。

### 20.3 `A7_CH32V305` 最新固件升级、`FT232H` 单通道回归与 GUI 硬件参考
- **`A7_CH32V305`（`XL19E80D` / `19E80DA`）更新复验**：使用最新 `main` 基线重新构建 `App/build_a7`（`20,328 B`），经 `XLinkStudio --flash --sn 19E80DA` 通过 WinUSB Bootloader `V2.1.0` 完成无损升级与 `--info` 复验 PASS。
- **`FT232H` 单通道生产回归（`PID=0x6014`）**：`-DFTDI_DEV=FT232H -DFTDI_EXTRA_INTF=NONE` 编译 `16,740 B`（RAM 仅 `7.8 KB`），刷入 `XL1549C1W` 后 Windows 10 原生免驱枚举 `USB\VID_0403&PID_6014\XL1549C1`（`Status=OK`），`XLinkStudio --info --sn 1549C1` 回读 `IsUsbHighSpeed=true, HWSPI, UID_SN`，D2XX MPSSE `0xAA` 同步回包 `0xFA 0xAA` **PASS**；复验后已刷回默认 `FT2232H + WinUSB (MI_02)`（`34,112 B`）并确认 `1549C1A` 恢复正常。
- **硬件设计参考内置 GUI**：已在 `tools/XLinkStudio/MainWindow.xaml` 新增「硬件设计参考 (原理图与接线)」标签页（`dotnet build -c Release` 0 告警 0 错误），并同步更新 `README.md` 与 `docs/DESIGN.md` 指引。

### 20.4 `T-VIV-07`：OpenOCD 0.12.0 `ftdi` 驱动（`MI_00` WinUSB）30 MHz Zynq-7020 实测 PASS
将 `XL1549C1W` 的 `MI_00` 通过 Zadig 切换为 **`WinUSB`** 后，使用本机 OpenOCD（`0.12.0+dev 2025-10-09`）`adapter driver ftdi`（`ftdi vid_pid 0x0403 0x6010`，`ftdi channel 0`，`ftdi layout_init 0x0008 0x000b`）对 `Hellofpga-7020` 执行实机 JTAG 扫链与 IR/DR 寄存器读回测试：
- **5,000 kHz 与 30,000 kHz（SPI1 36 MHz）双挡位全通（`RC = 0`）**：
  - `JTAG tap: zynq.pl tap/device found: 0x23727093 (mfg: 0x049 (Xilinx), part: 0x3727, ver: 0x2)`
  - `JTAG tap: zynq.cpu tap/device found: 0x4ba00477 (mfg: 0x23b (ARM Ltd), part: 0xba00, ver: 0x4)`
  - `irscan zynq.pl 0x09; drscan zynq.pl 32 0` 准确回读 IDCODE，无超时或位错。
- **Windows 驱动选型与多接口共存结论**：
  - **`MI_00 = WinUSB`**（推荐用于 OpenOCD）：OpenOCD `ftdi`（`MI_00`）与 `XLink CMSIS-DAP v2`（`MI_02`，`pyocd` / `agrv_openocd`）可**同时在线共存**，互不干扰。
  - **`MI_00 = libusb-win32`**（禁止使用）：不仅自身返回 `LIBUSB_ERROR_ACCESS`，还会连带阻塞 `libusb-1.0` 枚举同设备的 `MI_02` CMSIS-DAP 接口。
  - **`MI_00 = ftdibus.sys`**（官方 FTDI D2XX）：用于 Vivado `hw_server` / `XLinkStudio`；与 OpenOCD `ftdi` 的 `WinUSB` 驱动在 Windows 下互斥，按需在设备管理器或 Zadig 中切换即可。

### 20.5 AG32VF303 @ 200 MHz PLL 极限速率实测（`XL1549C1W` 标频 144 MHz 固件）
将 `AG32VF303` 接回 `XL1549C1W`（未改动生产固件），通过 `bench/ag32vf303_pll_test/` 烧录 200 MHz PLL 逻辑位流（`pll_test.bin`，3,217 B @ `0x80034000`，片上振荡器校准 = 77，耗时 3.12 s）与 MCU 固件（`ag32vf303_pll_test.bin`，1,540 B @ `0x80000000`，耗时 2.48 s），确认 `CLK_CNTL = 0x00001176`（`PLL_RDY=1 | PLL_ON=1 | HSE_RDY=1 | HSE_ON=1 | SRC_PLL=2`，200 MHz PLL 已锁定运行）后，使用 `bench/ag32vf303_pll_test/bench_ag32_pll.py` 测得全挡位 64 KiB SRAM 读写与 16 KiB Flash 擦写校验吞吐：

| 请求速率（实际 SPI2 SWCLK） | 64 KiB SRAM 写吞吐（耗时） | 64 KiB SRAM 校验吞吐（耗时） | 16 KiB Flash 擦写校验 | `agrv_openocd` 结论 |
|---|---|---|---|---|
| `1000 kHz`（`562.5 kHz`, `/256`） | `46.6 KiB/s`（`1373 ms`） | `1230.8 KiB/s`（`52 ms`） | **PASS**（`RC=0`） | PASS |
| `2250 kHz`（`2.25 MHz`, `/64`） | `155.7 KiB/s`（`411 ms`） | `3047.6 KiB/s`（`21 ms`） | — | PASS |
| `4500 kHz`（`4.50 MHz`, `/32`） | `275.9 KiB/s`（`232 ms`） | `4266.7 KiB/s`（`15 ms`） | — | PASS |
| **`9000 kHz`（`9.00 MHz`, `/16`）** | **`447.6 KiB/s`（`143 ms`，+9.6×）** | **`5818.2 KiB/s`（`11 ms`，+4.7×）** | **PASS**（`RC=0`） | **PASS（200 MHz PLL 下 OpenOCD 稳定上限）** |
| `18000 kHz`（`18.0 MHz`, `/8`） | — | — | — | FAIL（`Examination failed`） |
| `36000 kHz`（`36.0 MHz`, `/4`） | — | — | — | FAIL（`Examination failed`） |

- **底层 `DAP_Transfer (0x05)` `idle` 矩阵（200 MHz PLL vs 10 MHz HSI）**：
  - `9.0 MHz`：`i0 / i2 / i4 / i8 / i16 / i32` **全通**。
  - `18.0 MHz`：`i0 / i2 / i4 / i8 / i16 / i32` 单组 4 事务全通（OpenOCD 密集 `Examination` 下因背靠背 DM/progbuf 访问略超稳定余量，故 OpenOCD 推荐稳定上限为 **`9.0 MHz`**）。
  - `36.0 MHz`：`i0 / i2` 失败，`i4 / i8 / i16 / i32` **全通**——物理 36 MHz 所需 `idle` 从 10 MHz HSI 时的 **`32`** 骤降至仅 **`4`**（缩小 **8×**），直接印证 §18.2/§20.2 提出的「AG32VF303 片上 AHB3-AP 跨时钟域建立时间随系统主频成反比」根因模型。
- **最终结论**：在完全不修改 XLink 固件的前提下，仅将 AG32VF303 切至 200 MHz PLL，`agrv_openocd` 稳定上限即由 **`1.0 MHz` 提升至 `9.0 MHz`**，64 KiB SRAM 写吞吐由 **`46.6 KiB/s` 暴涨至 `447.6 KiB/s`（+9.6×）**，校验吞吐达 **`5,818.2 KiB/s`**，16 KiB Flash 擦写校验全通。


## 21. CH32V307 USB-FS / USB-HS 完整横向补测与 `0x8F`/M4/C3 固件加固（2026-12-21）

### 21.1 固件合入项（`App/User/`）
- **`0x8F` (`MPSSE_TCK_OUT_BYTES`) 硬件 SPI1+DMA 加速**（`ftdi_mpsse.c`）：消除原 `//TODO`，在 `spi1_hw_ready` 时以 `<= 512 B` 分块调用 `spi1_dma_burst(NULL, NULL, chunk, 1)`，并在分块间隙推进软定时器、UART 轮询与 EP0 中止响应。
- **`mpsse_reset()` 同步硬件 SPI 分频（M4）**（`ftdi_mpsse.c`）：复位时补调 `jtag_set_delay(0)`，避免上次会话 36 MHz 分频残留。
- **`time_ms` `volatile` 与 64 位 `SysTick->CNT` 原子读（C3 + `systick_drv.c` TODO）**（`main.c` / `main.h` / `cdc_uart.c` / `systick_drv.c`）：消除 32 位 RISC-V 读取 64 位计数器时的进位撕裂隐患。

### 21.2 CH32V307 强制 USB-FS vs USB-HS 全项补齐实测（`XL1549C1W`，JTAG→Zynq-7020 + SWD→STM32G031）
复现脚本：`tests/bench_jtag_xsdb_stm32.py` + `scripts/stm32/test_stm32g031_swd.py`（均已排除 `0x84` 内部环回，全程走真实 Zynq-7020 BYPASS 链与 `SPI1+DMA` / `SPI2` 双线 36 MHz）：

| 测试项 | CH32V307 强制 USB-FS (`144 MHz, SPI+DMA`) | CH32V307 USB-HS (`144 MHz, SPI+DMA`) | 说明 |
|---|---|---|---|
| **JTAG 最高合法 SPI 频率** | `36.0 MHz` | `36.0 MHz` | SPI1 `/4` 0 误码 |
| **D2XX JTAG TX-Only (`0x19`, 16 KiB)** | **`932.3 KiB/s`** (`954.7 KB/s`) | **`4,086.0 KiB/s`** (`4,184.0 KB/s`) | 32 KiB 块：`933.8` / `4,098.8 KiB/s` |
| **D2XX JTAG 全双工 (`0x39`, 16 KiB 真实 BYPASS)** | **`438.5 KiB/s`** (`449.0 KB/s`) | **`1,552.1 ~ 1,590.8 KiB/s`** | 修正 §6.1 `0x84` Bit-Bang 环回值 (`267.1 KB/s`) |
| **Vivado `xsdb` 4 KiB OCM 读 (`6 / 10 / 15 / 30 MHz`)** | **`74.3 / 73.1 / 68.7 / 53.9 KiB/s`** (优化前) | **`121.4 / 119.1 / 134.8 / 160.2 KiB/s`**（优化后；优化前 `97.4 / 83.0 / 74.6 / 53.0`） | 见 §21.3：`0x4B` 内联合并 + 短包 SPI 轮询将 30 MHz 提升 **3.02×** |
| **SWD STM32G031 OpenOCD 64K Flash 读 (36 MHz)** | **`695.9 KiB/s`** (`92.0 ms`) | **`1,251.8 KiB/s`** (`51.1 ms`) | 同在 USB-FS 下仍显著领先 120 MHz 软 Bit-Bang |
| **SWD STM32G031 pyOCD 4K SRAM 写 / 读 (36 MHz)** | **`355.7 / 388.4 KiB/s`** | **`905.3 / 623.2 KiB/s`** | pyOCD 64K Flash 读：`387.8` (FS) / `636.2 KiB/s` (HS) |
| **100 轮 JTAG+SWD 真并发压测** | **`0.96 s` PASS (0 误码)** | **`0.59 s` PASS (0 误码)** | 1 KiB `0x39` BYPASS + 1 KiB STM32G031 SRAM 写读校验 |

> **注（USB-FS 并发偶发超时观察）**：在 `强制 USB-FS` 首轮高负载并发时观察到一次 `SWD: Timeout reading from probe`（复测 `0.96 s` 全通），印证了 JTAG `jtag_in_submit()` 阻塞等待 200 ms 期间未轮询 `ftdi_poll_extra_intf()`（M2 非阻塞背压待改进项）在低带宽 FS 下会挤压 `MI_02` 响应窗口；USB-HS 下因 480 Mbps 带宽充裕全程稳定在 `0.58–0.59 s`。

### 21.3 Vivado `xsdb` 30 MHz 降速根因实测复盘与 `0x4B` + 短包 SPI 优化（3.0× 提速）
此前初版记录曾将 30 MHz 降速（`97.4 -> 53.0 KiB/s`）误归因于「Zynq ARM DAP 36 MHz 返回 `WAIT`」。经与 GPT 联合审查源码并在 `XL1549C1W` 上插入固件级 MPSSE 指令/SysTick 计时计数器及「解耦主机标称频率 vs 物理 SPI1 分频」对照实验后，实测彻底推翻 `WAIT` 假说并锁定真实根因：

1. **固件实测计数器证伪 `0x8F` 与 `WAIT` 假说**（18 MHz `SysTick->CNT` 采样，单轮 `xsdb` 含建链 + 预热 + 5 次 4 KiB 读）：
   - 全频段 **`0x8E = 0`、`0x8F = 0`**——Vivado 2023.1 `hw_server` 压根不发 `0x8E`/`0x8F` 产生 ARM DAP 空闲时钟，而是连续发送 **`0x4B`（TMS=0 只写命令，平均 `6.0–6.5 bit/条`）**。因此单纯给 `0x8F` 接 SPI1+DMA 在 CH32V307 上执行次数为 0。
   - 当 `hw_server` 名义频率从 `6 MHz` 升至 `30 MHz` 时，主机按名义频率按比例增加 Run-Test/Idle 等待周期，导致 `0x4B` 数量由 **`116,969` 条（`702,053 bit`）暴涨至 `212,256` 条（`1,377,286 bit`）**；原固件 `jtag_trans_tms_0_c()` 每 bit 仍读 TDO/查回环/走函数指针与状态机三态跳转，等效 TCK 仅 **`2.2 MHz`**，仅 `0x4B` 执行加状态机派发就吃掉 30 MHz 下总 `mpsse_execute` 耗时的 **>90%**（`tms = 625.0 ms`，`exec = 983.5 ms`，而 `in_busy = 0.00 ms`、`spi = 25.0 ms`）。
   - **解耦对照实验（固定 `hw_server = 30 MHz`，强制硬件 SPI1 分别跑 `9 / 18 / 36 MHz`）**：优化前 `18 MHz` 与 `36 MHz` 的 `spi_bursts`（`9,661` vs `9,659`）与 `tms` 次数（`206,275` vs `206,272`）完全一致，**36 MHz 下零额外 DAP `WAIT` 重试**；优化后吞吐随 SPI1 频率严格单调上升（`90.3 -> 108.0 -> 121.8 KiB/s`，诊断固件含打点开销）。
   - **GD32F350 对照补充核查**：`GD32F350_FT2232H_DAP` 启动代码 `system_gd32f3x0.c` 配置 `APB2 = AHB/2`，而其 `spi1_update_prescaler()` 按 `pclk = SystemCoreClock` 计算分频，导致 120 MHz 下标称 30 MHz 实际 SPI0 仅约 `15 MHz`；且其提速提交 `cae69cc` 同时改动了 GPIO 单寄存器切换、SPI 流水与主频，不能单归因于 `0x8F`。
2. **落地优化（`App/User/usbd_ftdi/ftdi_mpsse.c`）**：
   - **高频 `0x4B` 内联快路径 + 连续 `TMS=0` 合并**：在 `MPSSE_IDLE` 直接内联处理高频写 TMS（跳过三态跳转、函数指针与冗余 TDO 采样）；对连续相同 TDI 的 `TMS=0` 空时钟命令自动合并，累计 `>= 16 clk` 时直接借道硬件 SPI1 按目标分频发送（同时保持 `TMS=0` 与精确 `TDI` 电平），余数与非零 TMS 按频率限速的紧凑 `BCR/BSHR` 循环发送。
   - **短包 SPI1 (`<= 16 B`) 寄存器直轮询**：ARM DAP 4 B DR 扫描免除 DMA 通道重配与 `cdc_uart_poll(0)` 尾部开销，长包 (`> 16 B`) 仍保持 DMA1 + UART 并发轮询。
3. **优化前后生产固件实测对比（`XL1549C1W`, USB-HS, `34,856 B`）**：

| 指标 | 优化前 (`8e3c1b6`) | 优化后（本次） | 变化 |
|---|---:|---:|---:|
| **Vivado `xsdb` 4 KiB OCM 读 @ `6 MHz`** | `97.4 KiB/s` | **`121.4 KiB/s`** | **+24.6%** |
| **Vivado `xsdb` 4 KiB OCM 读 @ `10 MHz`** | `83.0 KiB/s` | **`119.1 KiB/s`** | **+43.5%** |
| **Vivado `xsdb` 4 KiB OCM 读 @ `15 MHz`** | `74.6 KiB/s` | **`134.8 KiB/s`** | **+80.7%** |
| **Vivado `xsdb` 4 KiB OCM 读 @ `30 MHz`** | `53.0 KiB/s` | **`160.2 KiB/s`** | **+202.3% (3.02×)** |
| **D2XX 16 KiB 真实 BYPASS (`0x19` / `0x39`)** | `4,086.0 / 1,552.1 KiB/s` | **`4,081.4 / 1,561.7 KiB/s`** | 持平（零回归） |
| **100 轮 JTAG+SWD 真并发压测** | `0.58 s` PASS | **`0.59 s` PASS (0 误码)** | 全通 |

测试完毕 `XL1549C1W` 已保持刷入最新加固后 `USB-HS` 生产固件（`34,816 B`）。

### 21.4 GPT 对抗代码审计与加固回归（`App/User/usbd_ftdi/ftdi_mpsse.c`）
针对提交 `319507f` 的 `0x4B` 连续 `TMS=0` 合并与短包 SPI1 轮询改动，由独立审计模型（`codex-astra-6.3-high`）完成逐行源码与 `.lst` 反汇编审计，共识别 **3 High / 4 Medium / 2 Low**。其中 **H1 / H2 / M1 / M2 / M3 / M4 / L1** 共 7 项已全部落地修复并实机回归通过；**H3**（`30 MHz -> 36 MHz` 性能分频表）经确认按设计**保留超频性能表**，不强制限频：

- **H1（低速短包 SPI 轮询饿死 6 Mbps UART RX DMA）**：`len <= 16 B` 直轮询路径增加 `spi1_prescaler <= SPI_BaudRatePrescaler_16`（`>= 9 MHz`）门限；`<= 4.5 MHz` 低速短包回退至 DMA + `cdc_uart_poll(0)` 路径，消除极端 500 kHz 连发 169×16 B 耗时 38.5 ms 溢出 8 KiB UART 环形缓冲的风险。
- **H2（未校验 `adbus_dir` 强切 SPI AF/输出）**：`0x4B` 内联快路径增加 `(adbus_dir & 0x0BU) == 0x0BU` 校验；`MPSSE_TRANSMIT_BYTES` 与 `0x8F` SPI 入口分别按需校验 `0x03U`（写 TDI）或 `0x01U`（仅 TCK）。
- **M1（非法 TMS 长度 `> 6` 时 bit7 TDI 泄露至 TMS 且快慢路径不一致）**：快路径入口与合并前瞻均校验 `len <= 6U`；快慢路径统一 `wdata & 0x7FU`，彻底杜绝非法长度触发差异或泄露。
- **M2（`nops == 0` 背靠背 `BCR->BSHR` 缺少建立时间余量）**：在 30 MHz 位翻转分支插入 `2 + 1` 个 `nop`，确保 `TCK` 低脉宽与 `TMS` 建立时间余量（单次 `xsdb` 30 MHz 实测 `127.6–137.1 KiB/s`，仍较优化前 `53.0 KiB/s` 提升 **2.4–2.6×**）。
- **M3（`USE_HWSPI == 0` 构建下 `tck_fast_nops` 未更新）**：将 `tck_fast_nops` 计算移出 `#if USE_HWSPI == 1`，在 `jtag_set_delay()` 中无条件同步。
- **M4（`0x4B` 合并期间切 PA7/TDI 为 SPI MOSI 复用引入毛刺 + 边沿顺序）**：新增 `JTAG_SPI_SCK_TO_AF()` / `JTAG_SPI_SCK_TO_IO()` 与 `sck_only` 参数，`0x4B` `TMS=0` 合并、纯读与 `0x8F` 仅将 SCK 切至 SPI AF，**TDI 全程保持静态 GPIO 推挽输出零毛刺**；同时在拉低 `TMS` 前先拉低 `TCK`。
- **L1（`CTLR2 = 0` 前置）**：移至 `SPE = 1` 使能之前，避免依赖上次调用状态。
- **全量实机回归结果（`XL1549C1W`, `34,816 B`, 0 告警 0 错误）**：
  - `tests/test_usb_mpsse_suite.py`（T-USB-01~09 全项协议/边界/回环/GPIO/延迟定时器/复位）：**ALL PASS**。
  - GPT 审计边界用例专项验证（M4 TDI 静态保持 `0xD6`/`0xD4`、M1 非法长度 `0x07` 同步 `fa aa`、H2 输入方向保护 `fa ab`、H1 低速 500 kHz 169×16 B `0x8F` 耗时 `38.9 ms` 同步 `fa aa`）：**ALL PASS**。
  - `tests/bench_jtag_xsdb_stm32.py --sn 1549C1A --mode d2xx`：16 KiB `TX(0x19)=4,079.3 KiB/s` / `FD(0x39)=1,506.5 KiB/s`，32 KiB `TX(0x19)=4,092.7 KiB/s` / `FD(0x39)=1,377.2 KiB/s`。
  - `tests/bench_jtag_xsdb_stm32.py --sn 1549C1A --mode xsdb`：`6 / 10 / 15 / 30 MHz` = **`118.5 / 116.0 / 129.4 / 137.1 KiB/s`**（全挡位 0 误码，30 MHz 仍为优化前 `53.0 KiB/s` 的 **2.59×**）。
  - **Vivado 2023.1.1 实机 Bitstream + VIO + ILA（`tests/vivado_xlink_36m_ilavio.tcl`, 30 MHz / SPI1 36 MHz）**：4.05 MB `top.bit` 连续 3 次烧录 **`1,205 / 997 / 1,225 ms`（最高 `32.46 Mbps`）**，`DONE=1, CRC_ERR=0`；VIO 写读 `a5/3c/f0/5a` 全匹配；ILA 1024 点触发上传 `23,494 B` **PASS**。
  - **Zynq-7020 JTAG QSPI Flash 擦/写/读/校验（`tests/test_zynq_qspi_jtag.tcl`, 30 MHz / SPI1 36 MHz）**：识别板载 `W25Q256JV`（JEDEC `0xEF 0x40 0x19`），对高地址安全扇区 `0x00FFF000`（4 KiB）执行备份（`1,423 ms`）→ 扇区擦除（`48 ms`）+ 查空 **PASS** → 16 页编程（`1,472 ms`）+ 全量回读（`1,294 ms`）1024/1024 字逐字校验 **PASS** → 原扇区无损恢复。
  - **STM32G031 SWD 扫频与 Flash 擦/写/读/校验（`XL1549C1W`, `SPI2` 双线 36 MHz）**：
    - 目标识别：`DPIDR = 0x0BC11477`、`CPUID = 0x410CC601`（STM32G03x Rev Z, 64 KiB Flash）**PASS**。
    - pyOCD 36 MHz：4 KiB SRAM 写 **`949.2~962.6 KiB/s`** / 读 **`678.1~729.0 KiB/s`**，64 KiB Flash 读 **`696.7~709.9 KiB/s`**；OpenOCD 36 MHz：4 KiB SRAM 写 **`1,000.5 KiB/s`**，64 KiB Flash 读 **`1,253.0~1,254.1 KiB/s`**（`1 / 2.25 / 4.5 / 18 / 36 MHz` 均 PASS；本次重插接线仅 `9.0 MHz` 单挡受飞线谐振/接触影响失败）。
    - 4 KiB Flash 无损擦/写/校验（`0x0800F000`, `-work-area-size 0`, `4 MHz` 与 `36 MHz`）：擦除→写入 `0xA55A1234` 填充 4096 B→回读校验 **4096/4096 B 100% 匹配**→擦除还原 **PASS**（耗时 `1.24 s`）。
  - `tests/bench_jtag_xsdb_stm32.py --mode concurrent`（100 轮 JTAG 1 KiB `0x39` BYPASS + SWD STM32G031 1 KiB SRAM 写读校验）：**`0.59~0.60 s` PASS（0 误码）**。

### 21.5 STM32G031 长地线 9 MHz 故障复盘、短地线复测与 DAP 中断/PHY 加固（2026-12-22）
- **9 MHz 与异步 SRAM Flash 故障定位（物理共地信号完整性）**：
  - 此前 §19（2026-12-20）一直使用长地线且 9 MHz 曾全通；但板卡重新插拔走线变化后，长地线条件下稳定复现 `9.0 MHz` 单挡失步及 OpenOCD 异步 SRAM Flash 擦写超时（`1 / 2.25 / 4.5 / 18 / 36 MHz` 正常）。
  - 经 `codex-astra-6.3-high` 独立审查 `App/User/dap/*` 与反汇编，并执行 6 组固件单变量 A/B 隔离实验（含 `PCLK1=72 MHz`、`s_delay_loops=0/1`、`swd_spi_wait_bsy()`、`swd_spi_rx_u32_fast()`、`PB13=10 MHz`、STM32G031 `HSIDIV=/2` 及 `500 kHz` 纯 GPIO Bit-Bang），确认非固件时序或总线逻辑缺陷，根因为长地线回流电感引起的 9 MHz 振铃叠加与 Flash 写入瞬态地弹。
  - **换用短地线验证（固件零改动，`191511a`）**：`scripts/stm32/test_stm32g031_swd.py --serial XL1549C1W --mode all` **100% PASS**（`9000 kHz` pyOCD `422.4 / 359.6 / 350.9 KiB/s`、OpenOCD `444.988 / 443.936 KiB/s`、`36000 kHz` 异步 SRAM Flash 写 `36.070 KiB/s` / 校 `181.926 KiB/s`），追加连续 3 轮 `--mode flash` 亦 **3/3 PASS**。
- **借鉴 GD32 `fa56991` 的 DAP 中断临界区与 PHY 卫生加固**：
  - 核对确认 `App/User/usbd_ftdi/cherryusb_port.c` 在未定义 `CONFIG_USB_HS`（强制 USB-FS）时启用的是 `OTG_FS_IRQn`，而 `dap_transport_usb.c` 与 `dap_phy_ch32v30x.c` 原先硬编码仅屏蔽 `USBHS_IRQn`（且 CH32V307 `ftdi_mpsse.c` 已自带 `TXE` 先于 `BSY` 等待，无需补 GD32 `c4abb22` 的 SPI 轮询修复）。
  - **`App/User/dap/dap_transport_usb.c`**：新增基于 QingKe V4F `0x800`（`gintenr`）保存/恢复的 `dap_usb_irq_lock()` / `dap_usb_irq_unlock()`（含 `fence.i` + 内存屏障），替换 `dap_transport_poll()` 中 5 处硬编码 `NVIC_DisableIRQ/EnableIRQ(USBHS_IRQn)`，支持嵌套安全且同时覆盖 USB-HS 与 USB-FS 构建。
  - **`App/User/dap/dap_phy_ch32v30x.c`**：
    1. `swd_usbhs_irq_mask()` / `swd_usbhs_irq_unmask()` 按 `CONFIG_USB_HS` 自动选择 `USBHS_IRQn` / `OTG_FS_IRQn` 并补充 `__asm volatile ("" ::: "memory")` 编译器屏障（36 MHz 热路径仍保持零 `fence.i`）。
    2. `dap_phy_set_clock()` 将 `SystemCoreClock / (2U * clock_hz)` 改为 `(SystemCoreClock / 2U) / clock_hz`，防止主机传入极端 `clock_hz >= 0x80000000U` 时 32 位乘法溢出。
    3. 同步修正 `swd_spi_rx_u32_fast()` 注释（仅在 `PCLK1/4 = 36 MHz` 启用）。
  - **编译与实机回归结果（`App/build` USB-HS `34,984 B` 与 `App/build_fs` USB-FS 均 0 告警 0 错误，`XL1549C1W` 实机短地线）**：
    - `scripts/stm32/test_stm32g031_swd.py --serial XL1549C1W --mode all`：**OVERALL PASS**
      - pyOCD 扫频（6/6 PASS）：`9000 kHz` = SRAM `421.2 / 360.8 KiB/s`、Flash `360.7 KiB/s`；`36000 kHz` = SRAM **`969.1 / 716.3 KiB/s`**、Flash **`713.7 KiB/s`**。
      - OpenOCD 扫频（6/6 PASS）：`9000 kHz` = load `444.346` / verify `166.632` / dump `445.813 KiB/s`；`36000 kHz` = load **`1333.333`** / verify `166.625` / dump **`1254.607 KiB/s`**。
      - 36 MHz 非破坏异步 SRAM Flash（`0x0800F000`, 4 KiB）：写 `35.864 KiB/s` / 校 `173.875 KiB/s`，原空白态还原 **PASS**。
    - `tests/bench_jtag_xsdb_stm32.py --sn 1549C1A --mode concurrent`（100 轮 JTAG 1 KiB `0x39` BYPASS + STM32G031 1 KiB SRAM 写读校验）：**`0.61 s` PASS（0 误码）**。
    - `tests/test_usb_mpsse_suite.py`（T-USB-01~09 全项）：**ALL PASS**。

### 21.6 真实 FT232H（Digilent HS2, `0x0403:0x6014`）同平台实测对照（2026-12-22）
在同一块 `HelloFPGA-7020`（`XC7Z020`）目标板与同一套测试脚本/Vivado 2023.1.1 环境下，接入真实 **FT232H**（`Digilent USB Device`, SN `210251A08870`, `VID:PID=0x0403:0x6014`）与 **CH32V307 XLink**（`XL1549C1W`, `USB-HS + SPI1 36 MHz`）横向实测对比：

| 测试项 | 真实 FT232H（Digilent HS2, `30 MHz`） | CH32V307 XLink（`USB-HS + SPI1 36 MHz`） | 对比结论 |
|---|---|---|---|
| **D2XX JTAG TX-Only (`0x19`, 16K / 32K)** | `3,231.1` / `3,242.9 KiB/s` | **`4,079.3` / `4,092.7 KiB/s`** | **XLink 领先 +26.2%**（SPI1 36 MHz 超频收益） |
| **D2XX JTAG 全双工 (`0x39`, 16K / 32K 真实 BYPASS)** | `1,463.6` / `1,385.9 KiB/s`（30 MHz 下 HS2 电平转换器 `0x39` 采样偶发位错；15 MHz 0 误码为 `1,066.9` / `1,000.4 KiB/s`） | **`1,506.5` / `1,377.2 KiB/s`**（36 MHz 0 误码） | **持平至 +2.9%**，且 36 MHz 全双工 0 误码 |
| **Vivado 4.05 MB Bitstream (`top.bit`, 30 MHz × 3 次)** | `1,239 / 1,242 / 1,382 ms`（最高 **`26.12 Mbps`**，`DONE=1, CRC_ERR=0`） | **`1,205 / 997 / 1,225 ms`**（最高 **`32.46 Mbps`**，`DONE=1, CRC_ERR=0`） | **XLink 平均快 ~12%，峰值领先 +24%** |
| **Vivado `xsdb` 4 KiB OCM 读 (`6 / 10 / 15 / 30 MHz`)** | **`258.0 / 354.5 / 397.4 / 349.3 KiB/s`** | `118.5 / 116.0 / 129.4 / 137.1 KiB/s` | 约真 FT232H 的 `39%~46%`（硬件 MPSSE 状态机在密集短指令 RTT 上占优；真 FT232H 同样在 30 MHz 略低于 15 MHz） |

#### 21.6.1 `xsdb` 4 KiB OCM 读（30 MHz）真实 USBPcap 原始指令流取证
在真实 FT232H（`210251A08870`）上用 `USBPcap` + `tshark` 抓取单次 `mrd -force 0x00000000 1024`（`30 MHz`，总耗时 `13.99 ms`，纯数据循环 `4.68 ms`）的完整 USB Bulk 原始包（`43` 笔 OUT 共 `69,151 B`，最大 `4,047 B`；`42` 笔有效 IN 共 `7,085 B`，最大 `748 B`；总计 `152,455` TCK bit，30 MHz 纯线耗时 `5.08 ms` / 36 MHz `4.23 ms`），逐字节解码得到精确指令分布（`0x8E` / `0x8F` 均为 `0` 次）：

| MPSSE Opcode | 含义 | 调用次数 | 总 TCK bit（占比） | 典型单次长度 |
|---|---|---:|---:|---|
| **`0x4B`** | 只写 TMS（`-ve` 出，不读 TDO） | `16,488` | `106,078`（`69.6%`） | 连续 `TMS=0` 空时钟：`24 b` × 935、`25 b` × 91，外加 `2,034~7,106 b` 长段 |
| **`0x3D`** | LSB 字节读写（`-ve` 出 / `-ve` 采） | `1,163` | `37,272`（`24.4%`） | `4 B`（`1,162` 次）、`11 B`（`1` 次） |
| **`0x1B`** | LSB 位只写（`-ve` 出，不读 TDO） | `1,420` | `2,101`（`1.4%`） | `1 b`（`1,199` 次）、`6 b`（`92` 次）、`3 b`（`92` 次） |
| **`0x3F`** | LSB 位读写（`-ve` 出 / `-ve` 采） | `1,163` | `2,331`（`1.5%`） | `2 b`（`1,162` 次）、`7 b`（`1` 次） |
| **`0x6F`** | TMS 位读写（`-ve` 出 / `-ve` 采） | `1,163` | `3,489`（`2.3%`） | 全部 `3 b`（`1,163` 次） |
| **`0x19`** | LSB 字节只写（`-ve` 出） | `37` | `1,184`（`0.8%`） | 全部 `4 B` |
| **`0x87`** | Send Immediate（立即刷回 IN） | `42` | `0` | 对应 42 轮 USB OUT→IN 往返 |

- **每 32-bit 字固定序列**：`0x4B(3b,0x01) -> 0x1B(1b,0x00) -> 0x3D(4B) -> 0x3F(2b,0x00) -> 0x6F(3b,0x03) -> 0x4B(TMS=0, 24~25b)`。
- **确定可优化瓶颈**：① `0x1B/0x3F/0x6F`（`3,746` 次/4 KiB）未入内联快路径；② `spi1_dma_burst()` 每 4 KiB 反复开关 `SPI1`（`SPE=1/0`）与重配 `CTLR1` 超 `2,180` 次；③ `jtag_write()` / `jtag_write_bulk()` 内 `% g_usb_mps` 硬件除法约 `3,500` 次/4 KiB；④ `led_notify_activity()` 按指令粒度被调用 `6,000+` 次/4 KiB。


#### 21.6.2 `xsdb` 热路径 4 项优化实测（`perf/xsdb-mpsse-hotpath`）与 `A7_CH32V305` 补测（2026-12-22）
- **优化内容**（`App/User/usbd_ftdi/ftdi_mpsse.c`、`App/User/usbd_ftdi/usbd_ftdi.c`，经 `GPT-6.3 Astra (low)` 静态审核并同步修复 2 项 High 风险：① `spi1_update_prescaler()` 不再在 `USBHS_IRQHandler` 复位路径中直接清 `SPE`，改为 `spi1_dma_burst()` 入口直接比对硬件 `CTLR1`/`CTLR2`；② `jtag_in_submit()` 在满缓冲提交失败时复位填充游标防越界）：
  1. `SPI1` 常驻 `SPE=1` 硬件寄存器比对复用（省去 4 KiB 周期内 2,180+ 次 `SPE` 启停与 `CTLR1` 重配）；
  2. `MPSSE_IDLE` 新增 `0x19`/`0x39`/`0x3D`（整包 4~512 B）、`0x1B`、`0x3B`/`0x3F`、`0x6B`/`0x6F` 内联快路径；
  3. `jtag_write()` / `jtag_write_bulk()` 用位掩码 `& (mps - 1U)` 替代 `% g_usb_mps` 硬件除法，并对 `<= 8 B` 改用内联短拷贝；
  4. `led_notify_activity()` 由逐指令降频至每 USB OUT 包一次。
- **PMODMaster（`CH32V307RCT6`, `XL1549C1W` / `1549C1A`, USB-HS + SPI1 36 MHz）实连 `HelloFPGA-7020`（`XC7Z020`）优化前后对比**：

| 测试项 | 优化前（`e9336fa`） | 优化后（`perf/xsdb-mpsse-hotpath`） | 提升幅度 | 真 FT232H（`210251A08870`） | 校验 |
|---|---:|---:|---:|---:|---|
| Vivado `xsdb` 4 KiB OCM Read @ `6 MHz` | `118.5 KiB/s` | **`150.5 KiB/s`** (`132.9 ms`) | **+27.0%** | `258.0 KiB/s` | 0 err |
| Vivado `xsdb` 4 KiB OCM Read @ `10 MHz` | `116.0 KiB/s` | **`151.6 KiB/s`** (`131.9 ms`) | **+30.7%** | `354.5 KiB/s` | 0 err |
| Vivado `xsdb` 4 KiB OCM Read @ `15 MHz` | `129.4 KiB/s` | **`198.8 KiB/s`** (`100.6 ms`) | **+53.6%** | `397.4 KiB/s` | 0 err |
| Vivado `xsdb` 4 KiB OCM Read @ `30 MHz` | `137.1 KiB/s` | **`224.6 KiB/s`** (`89.0 ms`) | **+63.8%** | `349.3 KiB/s` | 0 err |
| D2XX 16 KiB TX(`0x19`) / FD(`0x39`, BYPASS) | `4,079.3` / `1,506.5 KiB/s` | **`4,080.7`** / **`1,515.6 KiB/s`** | +0.0% / +0.6% | `3,231.1` / `1,463.6 KiB/s` | 0 err |
| D2XX 32 KiB TX(`0x19`) / FD(`0x39`, BYPASS) | `4,092.7` / `1,377.2 KiB/s` | **`4,093.4`** / **`1,384.7 KiB/s`** | +0.0% / +0.5% | `3,242.9` / `1,385.9 KiB/s` | 0 err |
| Vivado 4.05 MB Bitstream (`top.bit`, 30 MHz ×3) | `1,205 / 997 / 1,225 ms` (峰值 `32.46 Mbps`) | **`1,000 / 993 / 1,230 ms`**（峰值 **`32.59 Mbps`**） | 稳态领先 | `1,239 / 1,242 / 1,382 ms` (峰值 `26.12 Mbps`) | `DONE=1, CRC_ERR=0` |
| Vivado 36 MHz VIO 回环 + ILA 抓取 | PASS | **PASS**（VIO `a5/3c/f0/5a` 4/4 + ILA `23,494 B`） | — | — | 0 err |

- **`A7_CH32V305`（`CH32V305GBU6`, `XL19E80D` / `19E80DA`, SPI3 + DMA2）实连板载 `xc7a35t`（IDCODE `0x0362d093`, BYPASS `delay=1b`）同步实测**：
  - D2XX 16 KiB×16：TX(`0x19`) = **`4,092.6 KiB/s`** (`4,190.9 KB/s`)，FD(`0x39`, real BYPASS) = **`1,580.9 KiB/s`** (`1,618.9 KB/s`)，0 误码；
  - D2XX 32 KiB×8：TX(`0x19`) = **`4,101.0 KiB/s`** (`4,199.4 KB/s`)，FD(`0x39`, real BYPASS) = **`1,385.0 KiB/s`** (`1,418.3 KB/s`)，0 误码；
  - `xsdb` 链扫描正常识别 `Always TST 19E80DA` -> `xc7a35t (idcode 0362d093)`（无 ARM APU，不执行 OCM 读）。


#### 21.6.3 `xsdb` 6 项微优化实测（`PMODMaster`, `XL1549C1W`）与驱动/协议核查记录（2026-12-22）
- **优化内容**（`App/User/dap/dap_transport_usb.c`、`App/User/usbd_ftdi/cdc_uart.c`、`App/User/usbd_ftdi/ftdi_mpsse.c`、`App/User/usbd_ftdi/usbd_ftdi.c`、`App/User/usbd_ftdi/usbd_ftdi.h`，经多模型独立评审共识后落地）：
  1. **快速 USBHS 中断屏蔽**：新增 `usbhs_irq_mask_fast()` / `usbhs_irq_unmask_fast()` 直接写 `PFIC->IRER/IENR`，消除高频临界区调用 `NVIC_DisableIRQ` 触发 `fence.i` 冲刷 I-Cache 的开销；
  2. **热路径内联响应回写**：新增 `jtag_write_fast()` / `jtag_write_bulk4_fast()`，在未跨 USB 包边界且缓冲未满时零函数调用直接写入响应缓冲；
  3. **主循环空闲快跳**：在 `jtag_handle()`、`cdc_uart_poll()`、`dap_transport_poll()` 入口增加无事件快速返回，降低三通道并发空转开销；
  4. **GPIO 配置寄存器单次写恢复**：SPI1 短包复用切回 GPIO 时用预缓存 `saved_cfg` 单次写恢复 `GPIOA->CFGLR`，省去每 4 KiB 数千次 APB2 读-改-写；
  5. **36 MHz 短包 2-in-flight 流水线**：`spi1_dma_burst()` 对 4 B 级全双工短包采用预压入 + 背靠背 TX/RX 流水，压缩字节间总线气泡；
  6. **快路径入口条件合并**：在 `MPSSE_IDLE` 中将 `jtag_delay_value == 1`、非 loopback、方向位与 `spi1_hw_ready` 合并为 `fast_env` 单次判定，配合 `switch (m_cmd)` 派发。
- **`PMODMaster`（`CH32V307RCT6`, `XL1549C1W` / `1549C1A`, USB-HS + SPI1 36 MHz）实连 `HelloFPGA-7020`（`XC7Z020`）优化前后对比**：

| 测试项 | 初始基线（`73439a7`） | 上一轮（`c1a67c1`） | 本轮微优化 | 较 `c1a67c1` 提升 | 较 `73439a7` 累计提升 | 校验 |
|---|---:|---:|---:|---:|---:|---|
| Vivado `xsdb` 4 KiB OCM Read @ `6 MHz` | `118.5 KiB/s` | `150.5 KiB/s` | **`169.5 KiB/s`** | **+12.6%** | **+43.0%** | 0 err |
| Vivado `xsdb` 4 KiB OCM Read @ `10 MHz` | `116.0 KiB/s` | `151.6 KiB/s` | **`193.1 KiB/s`** | **+27.4%** | **+66.5%** | 0 err |
| Vivado `xsdb` 4 KiB OCM Read @ `15 MHz` | `129.4 KiB/s` | `198.8 KiB/s` | **`235.1 KiB/s`** | **+18.3%** | **+81.7%** | 0 err |
| Vivado `xsdb` 4 KiB OCM Read @ `30 MHz` | `137.1 KiB/s` | `224.6 KiB/s` (`17.809 ms/次`) | **`264.8 KiB/s`** (`15.103 ms/次`) | **+17.9%** | **+93.1%** | 0 err |
| Vivado `xsdb` 20×4 KiB 连续压测 @ `30 MHz` | — | — | **`252.5 KiB/s`** | — | — | 20/20 PASS, 0 err |

- **`A7_CH32V305`（`XL19E80D`）状态备注**：当前保留现场未动、未刷写、未回归（待接入 WCH-Link 后做只读 PC/栈核查，地址清单已保留于 `docs/AUDIT_A7_REGRESSION_GPT_LOW.md`）。
- **FTDI 官方驱动 EP0 Vendor 请求能力与 MPSSE `0xF0` 合规性核查结论**（基于本机 `ftd2xx.dll v3.2.21.1` / `ftdibus.sys v2.12.36.20` 静态导出表与分发逻辑分析，未触碰硬件）：
  - `ftd2xx.dll` 导出了 4 个未文档化（Undocumented）接口：`FT_VendorCmdGet`（IOCTL `0x2201ec` → 固定 `bRequest=0x20`, `bmRequestType=0xC0`）、`FT_VendorCmdSet`（`0x2201e8` → 固定 `bRequest=0x21`, `bmRequestType=0x40`）、`FT_VendorCmdGetEx`（`0x2201f4` → 固定 `bRequest=0x22`, `bmRequestType=0xC0`）、`FT_VendorCmdSetEx`（`0x2201f0` → 固定 `bRequest=0x23`, `bmRequestType=0x40`），单次载荷上限 `128 B`，`wValue` 由调用方控制（8-bit / 16-bit），多通道设备（如 `FT2232H`）由驱动自动填 `wIndex=通道号`。
  - `ftdibus.sys` 不支持调用方任意指定 `bRequest`；且固件此前选用的 `0x93`/`0x95` 在 `ftdibus.sys` 内部已被 FTDI 自身占用（`0x14000b936`、`0x14000bb0c`）。若后续希望经官方 D2XX 驱动走 EP0 跳转 Bootloader，应改用 `bRequest=0x21/0x23` 配合专属 `wValue` + 魔术字载荷。
  - MPSSE 带内 `0xF0` 不与 AN_108 任何官方指令冲突；但严格按 AN_108 §3.1，未知高位指令应立即回 `0xFA <op>`，而当前 `MPSSE_CUSTOM_F0` 会等待接收后续 4 字节后再在不匹配时回 `0xFA 0xF0`（主流工具仅用 `0xAA`/`0xAB` 同步，实战无冲突，属已知边界条件）。


#### 21.6.4 `A7_CH32V305`（`XL19E80D`）WCH-Link 现场定位、Bootloader V2.1.1 尾页修复与 EEPROM 超越界 EP0 (`0x90`/`0x91`) 全链路实测（2026-12-22）
- **WCH-Link 只读现场实锤**（`WCH-Link #1` 连接 `CH32V305GBU6`，ChipID `0x305b0568`，UID `cd-ab-a0-96-a7-bc-14-ff`，无复位 `allhavereset: false`）：
  - **Flash 页边界断层**：`0x0800A6E0~A6FF` 与新镜像 `App/build_a7/CH32V30x_JtagCable.bin` 完全一致（全 `0x08`），但从 256 B 页边界 `0x0800A700` 起整页残留旧固件 RISC-V 机器码（`f7 0f 0d 47 ...`），新镜像末尾 `168 B`（含整个 `.data` 段 `0x0800A724~A7A8`）完全未写入。
  - **RAM 因果链 100% 闭环**：开机 `.data` 拷贝将 `0x0800A770~A77F` 的旧指令码原样写入 `jtag_in_ep` (`0x2000004C`) 与 `jtag_out_ep` (`0x20000054`)，导致 `tx_msg[1].cb (0x200005C4) == 0` 且 `rx_msg[2].cb (0x20000690) == 0`（而运行期赋值的 UART `tx_msg[3].cb = 0x6A1E`、`rx_msg[4].cb = 0x6DC0` 正常）；UDC `out_ep[2]` 已收满 6 B（`f0 5a a5 1f 00 87`）但因回调为 `NULL` 永远停在 `NAK`。
- **实机踩坑与通道最终定型**：
  - 实机测试 `FT_VendorCmdGetEx`/`FT_VendorCmdSetEx` (`0x22`/`0x23`) 在 `FT2232H` (`19E80DA`) 上直接返回 `FT_IO_ERROR (4)`；反汇编 `ftdibus.sys v2.12.36.20` IOCTL 入口（`0x14000bce2..0x14000bd45`）证实驱动对 `bcdDevice & 0xFF00` 做硬编码白名单拦截，拒绝 `FT2232H (0x0700)` 与 `FT232H (0x0900)`。
  - 随即改用官方公开标准 API `FT_ReadEE (0x90)` / `FT_WriteEE (0x91)` 超越界地址通道（`FTDI_ENABLE_EEPROM_EXT_CMD=1`，同步关闭 `FTDI_ENABLE_LEGACY_EP0_93_95=0` 与 `FTDI_ENABLE_MPSSE_CUSTOM_F0=0`，彻底移除不可用的 `0x20`–`0x23` 死代码与宏），并同步更新 `tools/XLinkStudio/Services/D2xxNative.cs`。
- **`A7_CH32V305`（`XL19E80D` / `19E80DA` / `COM17` + 板载 `xc7a35t`）8 项全链路实机回归结果**：

| 测试项 | 验证内容 | 实测结果 |
|---|---|---|
| 1. 标准 EEPROM + `FT_ReadEE` 查版本（非 MPSSE 态） | `ReadEE(0/1)` 完好；`ReadEE(0x5A00..0x5A07)` 读 16 B 帧 | **PASS**：`[0]=0x0801, [1]=0x0403`；版本帧耗时 **`3.11 ms`**（`V1.6.0` / `BL V2.1.1` / `HS=1` / `0x8C19E80D`） |
| 2. MPSSE `0xF0` 停用合规 & 回环 | `0xAA` 同步、`0xF0` 严格 AN_108 §3.1 响应、`0x84/0x31/0x85` 回环 | **PASS**：`0xAA -> faaa`、`0xF0 -> faf0`、回环 `a55a3cc3` 0 误码 |
| 3. 标准 JTAG + MPSSE 并发查版本 + UART | 板载 `xc7a35t` IDCODE；MPSSE 态下并发 `FT_ReadEE`；`COM17` 打开关闭 | **PASS**：IDCODE = **`0x0362D093`**；MPSSE 态 `FT_ReadEE` 零干扰；`COM17` 正常 |
| 4. 错魔术字防护 + `FT_WriteEE` 软复位 | `WriteEE(0x5AA5, 0x1234)` 不应触发；`WriteEE(0x5AA4, 0x5253)` 软复位 | **PASS**：错魔术字安全忽略；软复位后 1.5 s 重枚举 App 正常 |
| 5. `FT_WriteEE` 免驱跳 Bootloader | `WriteEE(0x5AA5, 0xB007)` -> WinUSB `VID_4348&PID_55E1` `CMD_IAP_INFO` | **PASS**：稳定枚举 `XLINK-BL` **`V2.1.1`**（`0x08005000..0x08040000`） |
| 6. **尾页防呆回归（故意跳过 `VERIFY`）** | 对非 256 B 对齐镜像（`22,060 B`, `mod 256 = 44 B`）仅发 `ERASE->PROM->END` | **PASS**：`0.95 s` 刷完自动启动 App，`FT_ReadEE` 与 JTAG IDCODE `0x0362D093` 全部正常 |
| 7. 标准全量 IAP 升级（含 `VERIFY`） | 再次 `FT_WriteEE` 进 BL -> `ERASE->PROM->VERIFY->END` | **PASS**：`1.02 s` 全量校验通过并启动 App，IDCODE `0x0362D093` 正常 |
| 8. Xilinx Vivado `xsdb` / `hw_server` 兼容 | `xsdb` 连接并执行 `jtag targets` | **PASS**：正常识别 `Always TST 19E80DA` -> `xc7a35t (idcode 0362d093 irlen 6 fpga)` |

- **`PMODMaster`（`CH32V307RCT6`, `XL1549C1W` / `1549C1A`）同步刷入与双板同在线验证**：
  - 经 `WCH-Link #0` 刷入 `Bootloader V2.1.1` + `App/build`（`35,908 B`），`FT_ReadEE(0x5A00..0x5A07)` 实测返回 `acf00106000201016102331549c10155`（`App V1.6.0` / `BL V2.1.1` / `extra=2 WinUSB` / `uid=0x331549C1` / `HS=1`）；
  - Vivado `xsdb` 双板同在线扫描同时识别 `1549C1A`（`arm_dap 4ba00477` + `xc7z020 23727093`）与 `19E80DA`（`xc7a35t 0362d093`）。


#### 21.6.5 SWD 硬件复位引脚（`PB12 -> nRST`）实机验证（2026-12-22）
- **测试平台**：`PMODMaster`（`CH32V307RCT6`, `XL1549C1W` / `1549C1A`）通过 `PB12`（开漏 `SWD_nRST`）+ `PB13`（`SWCLK`）+ `PB14/PB15`（`SWDIO`）连接 `GD32F350G8`（`GD71CCCBW`）的 `NRST/SWCLK/SWDIO`，通过读取目标芯片 `RCU_RSTSCK`（`0x40021024`，bit 26 `EPRSTF = 0x04000000` 为外部引脚硬件复位标志，写 bit 24 `RSTFC = 0x01000000` 清除）区分真硬件引脚复位与软件复位：
  - **OpenOCD 0.12.0**（`reset_config srst_only srst_nogate connect_assert_srst`，`4 MHz`）：
    - 线态自检 `SWCLK/TCK = 1 SWDIO/TMS = 1 TDI = 0 TDO = 0 nTRST = 0 nRESET = 1`，`Connecting under reset` 识别 `SWD DPIDR 0x2ba01477`（Cortex-M4 r0p1）并成功停核（`pc: 0x080001ec, msp: 0x20000f10`）。
    - `AFTER_CONNECT_RESET: 0x04000000` → 写 `RSTFC` 清标志 `AFTER_CLEAR_FLAGS: 0x00000000` → 执行纯硬件 `reset halt` → `AFTER_HW_SRST: 0x04000000`（`EPRSTF=1, SWRSTF=0`，**PASS**）。
  - **pyOCD**（`unique_id='XL1549C1W'`, `connect_mode='under-reset'`, `frequency=4000000`）：
    - `1_UNDER_RESET_RSTSCK: 0x4000003` → `2_AFTER_CLEAR_RSTSCK: 0x2` → `Target.ResetType.HARDWARE` 后 `3_AFTER_HW_RST_RSTSCK: 0x4000000`（**PASS**）。
    - `DAP_SWJ_Pins` 独立开漏拉低/释放回读：`4_PIN_ASSERT_READBACK: asserted_lo=True released_hi=True`（**PASS**）。


#### 21.6.6 CH32V307 USBHS 帧号停滞故障缓解、SOF 看门狗实机注入验证与独立审计（2026-12-23）
> 完整证据分级（`[F]/[D]/[H]/[U]`）、寄存器核对、`wlink` 注入边界与 `GPT-6.3 Astra (low)` 代码审计详见专项文档：[docs/USBHS_PHY_FREEZE_INVESTIGATION.md](USBHS_PHY_FREEZE_INVESTIGATION.md)。

- **现场取证结论（`XL1549C1W` 连续两天两次偶发通信失效）**：
  - 调试器接入前 Windows 侧已出现 `Pipe error`（`DEVPKEY_Device_ProblemCode = 0`）；WCH-Link attach 后观测到 CPU、PFIC（`USBHS IRQ 85`）、RCC 时钟、主循环（`soft_timer_task` ↔ `dap_transport_poll`）及 CherryUSB 端点 DMA 均正常，但 `USBHS->FRAME_NO` 长期停在固定值（如 `0xC36C`），`SUSPEND = 0x00`、`MIS_ST = 0x21`（非 Suspend 非 Bus Reset）、`INT_FG = 0x00`（注：因后续发现 `wlink --no-detach dump` 本身可诱发停帧且缺少 HS 总线分析仪，自然故障瞬间总线上是否仍有 SOF 及与注入故障的内部等价性仍标记为待独立验证）。
  - 反汇编同时暴露 CherryUSB CH32HS 移植层 P0 隐患：`usb_dc_init()` 中非 `volatile` 的 `phy_delay` 延时循环被 `GCC -Os` 完全优化消除；且 `USBHS_IRQn` 在端点与 `INT_FG` 就绪前即开启、`usb_dc_deinit()` 为空壳、`USBHS_LINESTATE_MASK` 宏定义误为 `(2 << 4)`、`USBD_IRQHandler()` 缺少 `ep_idx` 越界防护。
- **故障注入与恢复路径实测对比（局部 DCD 重初始化 vs 系统复位）**：
  - 实测发现 `wlink -d 0 --no-detach dump 0x40023400 16`（及 `dump 0x40006C0C 12` 读 BKP）+ `resume` 可稳定诱发“调试器诱发的 USBHS 停帧故障”（`FRAME_NO` 冻结、`MIS_ST = 0x21`、OpenOCD `Pipe error`），适合作为 SOF 看门狗的故障注入手段。
  - **已测试路径对比**：当前 WCH SDK（`ch32v30x.h:5806`）在 `RCC->AHBRSTR` 中仅公开定义 `OTGFSRST`/`DVPRST`/`ETHMACRST`，未定义 USBHS 专用复位位。实测第一版局部 DCD 恢复（`usb_dc_deinit()` + `Delay_Ms(60)` + `usb_dc_init()`）未能恢复枚举（回读 `HOST_CTRL = 0x10`、`DEV_AD = 0`、`FRAME_NO = 0`；独立审计补充指出该实验存在 `Delay_Ms/Us` 停用 `SysTick` 及 CherryUSB Core 未完整复位的软件混杂因素，且 `HOST_CTRL.bit6` 实为 `UH_SOF_FREE`，不能直接视为 PHY 锁定标志）。改用 `usb_dc_deinit(0)` + 名义 `60 ms` 等待 + `NVIC_SystemReset()` 后，连续两次故障注入均在 `< 6 s` 内稳定重枚举恢复（2/2 PASS）。
- **P0 + P1 加固与实机闭环验证结果**：
  - **四目标零警告构建**：`App/build`（`text=36624`）、`App/build_a7`（`text=22816`）、`App/build_fs`（`text=36620`）、`App/build_ft232h`（`text=19448`）全部 0 警告 0 错误；反汇编确认 `<usbhs_busy_delay>`（`1200`/`600`/`25000`）完整保留。
  - **空闲抗误触发**：`XL1549C1W`（`1549C1A`）刷入新固件后连续空闲 6–12 s 零误触发，`XLinkStudio --info` 正常（`APP=V1.6.0 BL=V2.1.1 USB=HS EXTRA=WinUSB (MI_02)`）。
  - **实机故障注入自愈闭环**：向运行中的 `1549C1A` 注入 USBHS 停帧（`FRAME_NO` 停于 `0x2200`）后不触碰 USB 线缆与调试器，6 s 内看门狗完成名义 `3.0 s` 停帧判定 → 写跨复位取证寄存器 `BKP_DR3/4/5`（首轮注入后实读 `0x40006C0C`: `DR3=0x0001` 次数, `DR4=0x2200` 冻结帧号, `DR5=0x0021` `SUSPEND|MIS_ST`）→ `usb_dc_deinit(0)` 等待名义 `60 ms` → `NVIC_SystemReset()` → Windows 自动重枚举 `1549C1A`（`USB=HS`）；自愈后立即执行 OpenOCD SWD `nRST` 回归（`AFTER_CONNECT_RESET: 0x04000000`, `AFTER_HW_SRST: 0x04000000`）**全通**。
  - **双板同步升级**：`A7_CH32V305`（`19E80DA`）同步经免驱 `XLinkStudio --flash` 升级 `App/build_a7`（`22,948 B`），校验与 `USB=HS` 枚举全通。
  - **二期已知改进项**：`GPT-6.3 Astra (low)` 独立审计识别出 RAM `s_win_hits` 无法跨系统复位生效、MPSSE 超时后需中止返回错误等改进项，已登记于 `docs/USBHS_PHY_FREEZE_INVESTIGATION.md` §7.2。
