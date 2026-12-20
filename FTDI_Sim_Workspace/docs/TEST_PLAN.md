# FTDI_Sim_Workspace 综合验证与测试用例计划 (TEST_PLAN)

目标硬件：`PMODMaster_CH32V30x_20260405` (`CH32V307RCT6`, `J103`, `SN=2026040501`) → `Hellofpga-7020` (`XC7Z020-CLG400`, `PL IDCODE=0x23727093`, `ARM DAP=0x4BA00477`)，外加 `PA2 <-> PA3` (`J103` Pin 9–10) 串口自环。
隔离要求：同一主机上另接有一块 `SN=2025100501` (`Loc=0x12`) 的 Artix-7 (`xc7a35t`) 下载器，所有自动化脚本必须显式按序列号 `2026040501` / `jtag_target` 过滤，严禁误操作 A7 开发板。

---

## 一、USB 枚举、D2XX 与 MPSSE 协议边界测试（自动化 Python）

| 用例 ID | 测试项 | 覆盖重点与触发条件 | 通过判据 |
|---|---|---|---|
| **T-USB-01** | 枚举与多设备共存 | `VID=0403`, `PID=6014`(FT232H) / `6010`(FT2232H)，`SN=2026040501`，与 `2025100501` 同时在线 | Windows PnP 状态 OK，D2XX 与 `hw_server` 均独立识别两台设备 |
| **T-USB-02** | 512B 整数倍包 + `0x87` 边界 | 单次发送恰好 512 B、1024 B、2048 B 的 MPSSE 命令流且以 `0x87` 结尾（复现原 P0 死锁 Bug #1） | 100% 正常返回，无超时/挂起 |
| **T-USB-03** | OUT ZLP 与 Bus Reset 恢复 | 发送 0 字节 OUT 包、连续 `SIO_RESET` / `SIO_SET_BITMODE` 切换、拔插/端口复位 | 端点自动重新挂起，状态机与环形缓冲无残留，后续 `0xAA` 同步正常 |
| **T-USB-04** | 主机停读 IN 防死锁 | 连续下发大量带回读命令但不读 IN 端点 5 s 后恢复读取（复现原 P0 Bug #2/#3） | MCU 主循环与中断不死锁，控制传输与后续复位正常响应 |
| **T-USB-05** | `0xAA` / `0xAB` 非法指令同步 | 交替发送 `0xAA`、`0xAB`、未定义 opcode、混合长包 | 严格返回 `0xFA 0xAA` / `0xFA 0xAB`，无字节错位 |
| **T-USB-06** | `0x84`/`0x85` 内部回环 + `0x86` 分频 | 使能 `0x84` 后测试字节移位（`0x31`/`0x39` 等）与位移位（`0x33`/`0x3B`）及 `0x86` 多档分频 | 1~65536 B 全长度回环 100% 一致；关闭 `0x85` 后恢复正常 JTAG |
| **T-USB-07** | `0x80`/`0x81`/`0x82`/`0x83` GPIO 读写 | 测试方向寄存器切换、高四位输出回读、映射输入引脚 (`PB0`) 采样与未映射输入兼容上拉掩码 | 输出位回读与锁存一致，输入位不遮蔽实际引脚，且 Vivado 识别不受影响 |
| **T-USB-08** | Latency Timer 独立性与 Efinity 防饥饿 | 持续下发不带 `0x87` 的短响应指令（如 Efinity 模式），测试 Latency Timer 1 ms / 2 ms / 16 ms | 即使处于持续 OUT 流或非 IDLE 状态，定时器按期触发上传，不发生饥饿 |
| **T-USB-09** | `0x8E`/`0x8F`/`0x9C`/`0x9D` 纯时钟指令 | 下发各类纯 TCK 时钟指令，验证参数字节完整消耗 | 无后续命令流错位，时钟周期计数正确 |

---

## 二、Vivado 2018.3 / XSDB 全流程硬件回归测试（针对 Hellofpga-7020）

| 用例 ID | 测试项 | 操作方法与 Tcl/XSDB 命令 | 通过判据 |
|---|---|---|---|
| **T-VIV-01** | 链路识别与全频率扫描 | `open_hw` → `connect_hw_server` → 过滤 `2026040501`；依次设置 `PARAM.FREQUENCY`：`1 MHz`, `3 MHz`, `6 MHz`, `10 MHz`, `15 MHz`, `30 MHz` | 各频率下 `arm_dap_0` (`0x4BA00477`) 与 `xc7z020_1` (`0x23727093`) 稳定识别，无掉链 |
| **T-VIV-02** | SRAM `.bit` 烧录与吞吐基准 | 使用 Hellofpga-7020 工程比特流执行 `program_hw_devices`，连续重复 5 次，记录单次耗时与有效 MB/s | 5/5 次烧录成功，`DONE=1`，CRC 无错；硬件 SPI1+DMA 相比基线 Bit-Bang 显著提速 |
| **T-VIV-03** | 配置与启动状态寄存器回读 | 烧录前后通过 Vivado `report_property` 读取 `REGISTER.BOOT_STATUS`、`REGISTER.CONFIG_STATUS` (`DONE`, `INIT_B`, `CRC_ERROR`, `MODE_PINS`)；通过 XSDB 读取 Zynq PS `SLCR.BOOT_MODE` (`0xF800025C`) | 寄存器回读稳定无超时；`CRC_ERROR=0`、`DONE` 与实际状态一致、`SLCR.BOOT_MODE` 匹配拨码开关（JTAG/QSPI/SD） |
| **T-VIV-04** | VIO 实时交互压力测试 | 烧录含 VIO + 计数器/LED 的 7020 测试工程；Tcl 循环 100 次 `set_property OUTPUT_VALUE` → `commit_hw_vio` → `refresh_hw_vio` 校验输入探针回读 | 100/100 次写入与回读完全匹配，无 `hw_server` 断链或超时 |
| **T-VIV-05** | ILA 长稳触发与大深度抓取 | 烧录含大深度 ILA（如 4096~16384 深度、宽探针）的工程；循环执行 `run_hw_ila` → `wait_on_hw_ila` → `upload_hw_ila_data` 持续 ≥ 10 分钟，并覆盖 `display_hw_ila_data` 波形上传 | ≥ 10 分钟零断链、零丢包、零 `TDO` 校验错，捕获数据与预期计数器序列 100% 吻合 |
| **T-VIV-06** | QSPI Flash 烧录、校验与重启动 | 在 Vivado/XSDB（或 `program_flash`）对 7020 / A7 板载 Flash 写入并校验、Boot from Flash | 已由 A7 `W25Q128BV` 烧录校验与 Boot from Flash 覆盖（免测物理断电） |
| **T-VIV-07** | OpenOCD 兼容性测试 | 使用本机 OpenOCD 0.12.0 (`ftdi` 驱动) 扫描链 | **PASS**（5 MHz / 30 MHz Zynq-7020 扫链与 IR/DR 校验全通；Windows 需 `MI_00` 绑定 `WinUSB` 且可与 `MI_02` CMSIS-DAP v2 共存，详见 `TEST_REPORT.md` §20.4） |

---

## 三、Efinity 生态兼容性测试（如本机或目标板可用）

| 用例 ID | 测试项 | 覆盖重点 | 通过判据 |
|---|---|---|---|
| **T-EFI-01** | Efinity Programmer 识别与连续下载 | Efinity 偏向依赖 Latency Timer 而非每包带 `0x87`；验证识别、SRAM 下载、Active SPI Flash 烧录 | 不卡死、不超时、烧录校验通过 |

---

## 四、FT2232H 双通道并发测试（Ch A JTAG + Ch B UART 自环）

硬件前提：`J103` Pin 9 (`PA2` USART2_TX) 与 Pin 10 (`PA3` USART2_RX) 外部短接。

| 用例 ID | 测试项 | 覆盖重点 | 通过判据 |
|---|---|---|---|
| **T-UART-01** | 全波特率自环与边界包长 | 测试 9600、115200、921600、1500000、2000000、3000000 bps；覆盖 1 B、62 B、63 B、64 B、510 B、512 B、4096 B、64 KB 随机包（重点覆盖环形缓冲回绕 `ctx_rp=0`） | 零丢字节、零错字节、零缓冲区越界（验证 P0 Bug #6 修复） |
| **T-UART-02** | Line Coding 边界与异常值 | `wValue=0` 分频保护、不同数据位/停止位/校验位切换、频繁开关串口 | 不触发除零异常或死机 |
| **T-DUAL-01** | Ch A + Ch B 并发高压测试 | Ch B 持续 2 Mbps 全双工收发校验的同时，Ch A 执行 Vivado 连续 5 次 SRAM 烧录 + ILA 循环抓取 | 两通道互不干扰：UART 零错码，JTAG 零断链、无吞吐骤降 |

---

## 五、Bootloader 与固件升级可靠性测试（Step B）

| 用例 ID | 测试项 | 覆盖重点 | 通过判据 |
|---|---|---|---|
| **T-BL-01** | EP0 软触发进入 Bootloader | App 运行时通过 USB EP0 Vendor 请求触发 `BKP_DRx` 标志，完成控制传输状态阶段后延迟复位进入 IAP | 主机收到正常 ACK，设备干净重枚举为 IAP 设备 |
| **T-BL-02** | 升级中途断电 / 损坏固件恢复 | 写入不完整或 CRC 错误的 App 后复位 | Bootloader 检测到校验失败，停留在 IAP 模式等待重刷，不变砖 |
| **T-BL-03** | IO 按键兜底进 Bootloader | 上电按住兜底 IO 键 | 强制进入 IAP 模式 |

---

## 六、回归门禁与分阶段验收

- **Step 1a 验收**：`T-USB-01 ~ T-USB-09` 全绿 + `T-VIV-01 ~ T-VIV-05` 全绿（Bit-Bang 稳态基线）。
- **Step 1b 验收**：硬件 SPI1 + DMA 启用后，`T-USB-01 ~ T-USB-09` + `T-VIV-01 ~ T-VIV-06` 全绿，且记录 `T-VIV-02` 烧录耗时对比。
- **Step 2 / 3 验收**：FT2232H 模式下 `T-UART-01 ~ T-DUAL-01` 全绿，同时回归 FT232H 单通道构建。
- **Step B 验收**：`T-BL-01 ~ T-BL-03` 全绿。
