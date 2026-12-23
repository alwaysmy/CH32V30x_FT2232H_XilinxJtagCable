# CH32V307 USBHS 帧号停滞故障调查、复现注入与自动恢复设计

> **文档状态**：阶段性闭环（工程缓解已实机验证并合入 `b6e1c38`；根因隔离与二期看门狗加固待续）
> **最后更新**：2026-12-23
> **独立代码与证据审计**：`GPT-6.3 Astra (low)` 只读审查 `b6e1c38`

## 0. 证据分级约定

为避免将“实机现象”“推断假设”与“已证实硬件结论”混为一谈，本文统一采用四级证据标识：

| 标识 | 含义 | 本案示例 |
|---|---|---|
| **[F] Fact** | 直接实测读数或源码/反汇编确定事实 | `BKP_DR4` 回读 `0x2200`；`App/Debug/debug.c` `Delay_Ms()` 退出时关闭 `SysTick` |
| **[D] Derived** | 可由 `[F]` 严格逻辑推导的必然结论 | `NVIC_SystemReset()` 会重置 `.bss`，因此静态 RAM `s_win_hits` 限频必然失效 |
| **[H] Hypothesis** | 有部分证据支持但存在竞争解释的合理假设 | 调试器 `halt` 或芯片 PHY/SIE 内部异常导致 `FRAME_NO` 停走 |
| **[U] Unknown** | 缺乏独立测量手段、当前无法判定的事项 | 故障瞬间 USB 2.0 HS 物理总线上主机是否仍在发 SOF |

---

## 1. 调查摘要

**核心结论**：已确认 CH32V307 USBHS 存在可观察的帧号停滞与通信失效现象，并通过调试器故障注入验证了基于 `FRAME_NO` 监测和 `NVIC_SystemReset()` 的自动恢复能力（实机连续 2/2 注入均在 6 s 内自主重枚举恢复）[F]。**但自然故障与注入故障的内部等价性、故障瞬间物理总线是否仍有 SOF、以及具体失效硬件域仍待独立观测验证 [U]。当前 `b6e1c38` 方案定性为“经过实机验证的工程缓解与自动恢复措施”，尚不能定性为“USBHS 硅片锁死的根因根治”。**

---

## 2. 硬件与软件基线

- **目标板卡**：`PMODMaster`（`CH32V307RCT6`，序列号 `XL1549C1W` / `1549C1A`，标频 `144 MHz`，USB-HS 480 Mbps）；同步升级对照板 `A7_CH32V305`（`CH32V305GBU6`，`XL19E80D` / `19E80DA`）。
- **固件基线**：App `V1.6.0` + Bootloader `V2.1.1`，USB 协议栈为 `CherryUSB` CH32HS 移植层，加固提交 `b6e1c38`。
- **主机与调试环境**：Windows 10/11 xHCI 主机、FTDI D2XX / WinUSB（`MI_02` CMSIS-DAP v2）、OpenOCD `0.12.0`、板载 `WCH-LinkE`（`wlink` CLI）。

---

## 3. 自然故障现场记录（2026-12-21 / 2026-12-22）

`XL1549C1W` 在两天内发生两次自然通信失效，两次均在**未触碰 USB 线缆与 Hub** 的前提下，先在 Windows 端出现业务失败，随后通过 `WCH-LinkE` 读取芯片状态：

### 3.1 调试器接入前已存在的事实 [F]
- Windows 端 `DEVPKEY_Device_ProblemCode = 0`（操作系统仍认为设备在线），但 OpenOCD / D2XX 的 EP0/EP5 事务全部报 `Pipe error` 或物理层超时。

### 3.2 `wlink -d 0 --no-detach` 接入后的观测快照 [F]
- **2026-12-21 现场**（见 `docs/TEST_REPORT.md` §20.1）：
  - CPU 与中断：`dpc = 0x00008d76`（`led_hw_write`）、`mepc = 0x0000caa4`、`mcause = 0x80000055`（IRQ 85 = `USBHS_IRQn`）、`PFIC` 中 `USBHS_IRQn` 使能正常、`IPR = 0`，无 HardFault 或关中断死锁。
  - USBHS 寄存器：`CONTROL = 0x39`、`INT_EN = 0x27`、`DEV_AD = 0x15`、`SPEED_TYPE = 0x01`（HS），两次间隔 `> 60 s` 采样 `USBHS->FRAME_NO` 停在 `0x4024`。
  - 恢复动作：执行 `wlink reset` 后立即重新枚举恢复。
- **2026-12-22 现场**：
  - CPU 与主循环：`mstatus = 0x6088`（全局中断使能），PFIC `USBHS_IRQn (85)` 使能正常；`resume` 运行 `300 ms` 后再次 `halt`，PC 从 `0x000094da`（`soft_timer_task`）推进到 `0x0000d032`（`dap_transport_poll`），主循环持续正常推进。
  - USBHS 端点与控制寄存器：`UEP0_RX_CTRL = 0x00`（ACK）、`UEP5_RX_CTRL = 0x20`（`AUTOTOG | ACK`）、`UEP1/3_TX_CTRL = 0x00`（ACK）、`CONTROL = 0x39`、`HOST_CTRL = 0x50`、`INT_EN = 0x27`、`DEV_AD = 0x14`、`MIS_ST = 0x21`、`SUSPEND = 0x00`、`INT_FG = 0x00`。
  - 帧号与中断：超过 `90 s`（含 `resume` 期间）多次采样，`USBHS->FRAME_NO` 停在 `0xC36C`，期间 0 次 USBHS 中断到达 CPU（`mepc` 保持 `0x0000521a`）。
  - 恢复动作：仅执行 `wlink -d 0 reset`（未插拔 USB 线），2 s 内重新枚举并恢复全部功能。

> **重要方法论警示（观测污染风险）[D]**
> 后文 §5 发现，`wlink -d 0 --no-detach dump` 本身就能在正常运行的设备上诱发 `FRAME_NO` 停走。因此，上述两次自然现场中“调试器接入前 USB 通信已失败”是 100% 确定事实 [F]，但“调试器接入**之前** `FRAME_NO` 是否已经冻结”缺乏独立于 `wlink` 的旁路证据 [U]。后续必须依赖跨复位 `BKP_DR3/4/5` 遥测（完全不接调试器运行）来采集无污染的自然现场数据。

---

## 4. 关键寄存器字段核对与勘误 [F]

结合 `App/Peripheral/inc/ch32v30x_usb.h`、`App/Peripheral/inc/ch32v30x.h` 与 `App/third_party/CherryUSB/port/ch32/ch32hs/usb_dc_usbhs.c`，对核心寄存器做严格边界界定：

| 寄存器 / 字段 | 头文件定义 | 实测读数 | 准确解读与常见误区纠偏 |
|---|---|---|---|
| `RCC->AHBRSTR` | `ch32v30x.h:5806` 仅公开定义 `RCC_OTGFSRST (bit12)`、`RCC_DVPRST (bit13)`、`RCC_ETHMACRST (bit14)` | — | 当前 WCH SDK **未公开定义** USBHS 专用 AHB 复位位（`0x0800 / bit11` 仅存在于 `RCC_AHBPCENR` 时钟使能寄存器）[F]。不可据此断言芯片内部绝对不存在未公开复位机制，也不建议盲写保留位。 |
| `USBHS->HOST_CTRL` | `ch32v30x_usb.h:447-448`：`bit6 (0x40) = USBHS_UH_SOF_FREE`，`bit4 (0x10) = USBHS_UH_PHY_SUSPENDM` | 正常枚举后 `0x50`；局部重初始化失败后 `0x10` | **勘误**：`usb_dc_usbhs.c:116` 主动写入的值就是 `0x10`（`USBHS_PHY_SUSPENDM`）[F]。`bit6` 在厂商头文件中是 Host 命名（`UH_SOF_FREE`），**不能将其解读为 Device 模式 PHY PLL 锁定指示或锁死判据**；两组数据处于不同 USB 枚举阶段（`DEV_AD=0x14` vs `0x00`），`0x10 -> 0x50` 的跃迁时机待冷启动分阶段实测。 |
| `USBHS->MIS_ST` | `ch32v30x_usb.h:268-276`：`bit5 = SIE_FREE (0x20)`，`bit3 = BUS_RESET (0x08)`，`bit2 = SUSPEND (0x04)`，`bit0 = SPLIT_CAN (0x01)` | `0x21` | 仅可确认当前寄存器未置 `BUS_RESET` 与 `SUSPEND`，且 `SIE_FREE=1` [F]。`SIE_FREE=1` 不能反证 SIE 未异常，Host 语义位在 Device 模式下的有效性也需实测核对。 |
| `USBHS->SUSPEND` | `bit5:4` 为 `LINESTATE`（`0x30` 掩码） | `0x00` | 仅代表寄存器回读值为 `0x00` [F]；无外部 USB 协议分析仪时，不能仅凭此字节断定物理总线长期处于 SE0 或主机已停止发送 SOF。 |
| `USBHS->INT_EN` | `0x27` = `SETUP_ACT \| TRANSFER \| DETECT \| SUSPEND` | `0x27` | **未使能 SOF 中断** [F]。因此在空闲无业务传输阶段，0 次 USBHS 中断与 `FRAME_NO` 停走并非两条完全独立的锁死证据；真正有诊断价值的是“主机发事务失败 + `FRAME_NO` 停走 + CPU 主循环正常”。 |

---

## 5. 调试器诱发的 USBHS 停帧故障注入（复现方法与边界）

### 5.1 稳定触发步骤 [F]
在 `PMODMaster`（`XL1549C1W` / `1549C1A`）正常 USB-HS 枚举且运行稳定（空闲 6–12 s 零误触发）后，通过板载 `WCH-LinkE` 执行任意内存读取并保持不 detach 再恢复运行：

```powershell
# 读取 USBHS 寄存器基址（0x40023400）或甚至读取完全无关的 BKP 寄存器（0x40006C0C）均可触发
wlink -d 0 --no-detach dump 0x40023400 16
wlink -d 0 resume
# 或：
wlink -d 0 --no-detach dump 0x40006C0C 12
wlink -d 0 resume
```

**观测现象 [F]**：
- 正常健康快照（`0x40023400`, 16 B）：`39 50 27 14  ac 63 00 00  01 21 00 c0  00 00 00 00`（`FRAME_NO=0x63ac` 正常每 125 µs 递增）。
- 执行上述 `dump` + `resume` 后：`FRAME_NO` 立即冻结在 `dump` 瞬间的帧号（如 `0x644c`、`0x2200`），`MIS_ST = 0x21`，主机侧 OpenOCD 立刻出现 `Pipe error`，且固件 `resume` 后无法自行恢复。
- 在开启 SOF 看门狗的 `b6e1c38` 固件上，保持不碰 USB 线缆，等待约 3–6 s 即自动完成复位与 Windows 重枚举。

### 5.2 为什么连读 BKP 也会触发？两条竞争因果链 [H]
读取 `0x40023400`（USBHS）与读取 `0x40006C0C`（BKP）均会触发同样现象，直接降低了“USBHS 寄存器存在 read-to-clear 副作用”的可信度 [D]。两者共有的操作是 `wlink` SDI/DM 建立调试会话、`halt` CPU、`--no-detach` 保留调试态及跨命令间隔恢复。存在两条尚未隔离的竞争路径 [H]：

1. **路径 A（主机/链路主导）**：`wlink` 两次独立命令间 CPU 被 `halt` 数百毫秒 → 固件无法及时响应 USB 事务 → 主机/Hub 触发事务错误或端口状态切换 → 停止向设备发送有效 SOF → `FRAME_NO` 冻结。
2. **路径 B（调试模块/外设主导）**：CH32V307 调试模块（DM/SDI）在 `halt`/`resume` 期间干扰 USBHS 时钟门控或内部状态机 → `resume` 后无法继续解析总线上仍在发送的 SOF → `FRAME_NO` 冻结 → 主机事务报 `Pipe error`。

### 5.3 准确命名与适用边界
- **正式命名**：**调试器诱发的 USBHS 停帧故障注入（Debugger-induced USBHS frame stall）**。
- **适用边界**：作为**验证 SOF 看门狗检测链路、`BKP_DR3/4/5` 取证记录与系统复位自愈闭环的故障注入手段**完全有效 [F]；但在未同步抓取 USB 2.0 HS 总线 SOF 与 `halt` 时长前，**不得宣称其与自然现场故障内部机理 1:1 等价** [U]。

---

## 6. 局部软重初始化失败 vs 全芯片系统复位成功分析

### 6.1 两组实测对照 [F]
1. **第一版局部恢复（失败）**：看门狗触发后执行 `usb_dc_deinit(0)` → `Delay_Ms(60)` → `usb_dc_init(0)`，不执行系统复位。结果设备无法重枚举，回读 `0x40023400` 为 `39 10 27 00  00 00 00 00  01 21 00 00  00 00 00 00`（`CONTROL=0x39, HOST_CTRL=0x10, INT_EN=0x27, DEV_AD=0x00, FRAME_NO=0x0000, MIS_ST=0x21`）。
2. **第二版全芯片复位（2/2 成功）**：看门狗触发后写入 `BKP_DR3/4/5` → `usb_dc_deinit(0)` → `IWDG_ReloadCounter()` → `Delay_Ms(60)` → `IWDG_ReloadCounter()` → `NVIC_SystemReset()`。连续两次故障注入均在 `< 6 s` 内完成自动重枚举恢复，回读 `0x40006C0C` 为 `01 00 00 00  00 22 00 00  21 00 00 00`（`BKP_DR3=1, DR4=0x2200, DR5=0x0021`），随后 OpenOCD SWD `nRST` 回归全通（`AFTER_CONNECT_RESET: 0x04000000`, `AFTER_HW_SRST: 0x04000000`）。

### 6.2 审计揭示的软件混杂因素（为何不能据此断言“唯有全芯片复位可恢复”）
独立代码审查在第一版局部恢复路径中发现了两个此前未隔离的软件侧混杂因素 [F]：
1. **`Delay_Ms()` / `Delay_Us()` 与主循环 `SysTick` 冲突（重大发现）**：`App/Debug/debug.c` 的 `Delay_Ms()` 和 `Delay_Us()` 会将 `SysTick->CTLR` 改为向下计数模式并在退出时执行 `SysTick->CTLR &= ~(1 << 0)` **关闭 `SysTick`**。正常冷启动时 `main.c:205-206` 在 `usb_dc_user_init()` 之后调用了 `reset_timer()` 重新开启 `SysTick` 向上自由计数；而第一版热恢复调用 `Delay_Ms(60)` 和 `usb_dc_init()`（内含 `Delay_Us(200)`/`Delay_Us(10)`）后未调用 `reset_timer()`，导致返回主循环后 `time_ms` 停摆或因 `tcnt < last_tcnt` 回绕计算产生巨大伪增量。
2. **CherryUSB Core 与独立静态状态未完整重建**：仅调用 DCD 层的 `usb_dc_deinit/init` 未同步复位 `g_usbd_core[0]`、`epx_tx_data_toggle[]` 及应用层 FTDI/DAP 传输状态；且 `RCC_USBHSPHYPLLALIVEcmd(DISABLE)` + 关闭 AHB 时钟并不等价于模拟 PHY 彻底断电复位。

> **结论收紧**：上述软件混杂因素虽然不足以单独解释 `FRAME_NO = 0x0000`，但意味着第一版局部恢复实验并非纯净的硬件对照实验 [D]。因此准确表述应为：**“在已测试路径中，局部 DCD 重初始化未能恢复枚举，而 `usb_dc_deinit(0)` + 名义 `60 ms` 等待 + `NVIC_SystemReset()` 方案在 2/2 次注入测试中稳定恢复”**，而不是“唯有全芯片复位才能恢复”。在当前工程约束下，直接采用 `NVIC_SystemReset()` 同步重建 CPU/RCC/Bootloader/CherryUSB/SysTick 全部状态是合理且低风险的工程选择。

---

## 7. `b6e1c38` 已落地加固与独立代码审计清单

### 7.1 `b6e1c38` 已完成项 [F]
- **P0 底层驱动卫生**（`usb_dc_usbhs.c` / `cherryusb_port.c` / `usb_ch32_usbhs_reg.h` / `ftdi_mpsse.c`）：
  - 用 `volatile` + `nop` 的 `usbhs_busy_delay()` 替换原被 `GCC -Os` 完全优化消除的 `phy_delay` 循环（反汇编确认保留，具体物理脉宽受主频与指令周期影响，名义值约 `25 / 12 / 500 µs`）。
  - 修正初始化中断时序：初始化前关 `USBHS_IRQn` 并清 pending，待 `INT_FG` 清零与 EP0 就绪后再开中断并拉高 `USBHS_DEV_PU_EN`；补齐 `usb_dc_deinit()`。
  - 修正 `USBHS_LINESTATE_MASK` 宏定义为 `(3 << 4)`（属寄存器定义修正，当前 DCD 路径未引用）。
  - `USBD_IRQHandler()` 增加 `ep_idx >= USB_NUM_BIDIR_ENDPOINTS`（当前配置为 `8`）越界防护。
- **P1 顶层 SOF 看门狗**（`ftdi_usbhs_sof_wdg_poll()` in `usbd_ftdi.c`，仅在 `main()` 顶层轮询）：
  - 采样间隔不小于 `50 ms`，连续 `60` 次（正常调度下名义约 `3.0 s`）`FRAME_NO` 不变触发；触发前写 `BKP_DR3`（累计次数）、`BKP_DR4`（冻结帧号）、`BKP_DR5`（`(SUSPEND << 8) | MIS_ST`），随后 `usb_dc_deinit(0)` + 喂 IWDG + 名义 `60 ms` 等待 + `NVIC_SystemReset()`。

### 7.2 `GPT-6.3 Astra (low)` 审查发现的二期加固项与实机闭环结果 [F]

以下 P1/P2 项均已全部合入固件，并在 `PMODMaster`（`1549C1A`）与 `A7_CH32V305`（`19E80DA`）上完成四目标零警告构建与实机闭环验证：

| 编号 | 级别 | 位置 | 问题描述 | 已落地修复与实机验证 |
|---|---|---|---|---|
| **W01** | **P1** | `usbd_ftdi.c` | `static s_win_hits / s_win_start_ms` 位于普通 RAM，每次 `NVIC_SystemReset()` 后归零，防重连风暴限频失效 [D]。 | **已修复**：改用 `BKP_DR6` 存储跨复位连续自动恢复计数（上限 `2` 次），连续健康收帧满 `60 s` 自动清零 `BKP_DR6`（保留累计 `BKP_DR3`）。 |
| **W02** | **P1** | `ftdi_mpsse.c` | 36 MHz 短包关中断快路径的 `tmo = 2000U` 超时后仍继续读 `DATAR`，存在静默吐脏数据风险 [F]。 | **已修复**：任一等待超时经统一出口恢复 `usbhs_irq_unmask_fast()`、清 `SPE`/排空 `DATAR`/`STATR`、递增 `g_jtag_spi_tmo_cnt` 并填充 `0xFF` 显式报错。 |
| **W03** | **P1** | `usbd_ftdi.c` | 触发复位前二次复核未重读 `DEV_AD`、`FRAME_NO` 与事件时间，存在 ISR 竞态窗口 [F]。 | **已修复**：引入单调递增 `g_usb_session_gen`，最终复位前重核代次、配置态、地址、帧号与总线状态。 |
| **W05** | **P2** | `usbd_ftdi.c` | `s_seen_active` 在 Suspend/Resume 或极快重枚举间可能残留跨会话状态 [F]。 | **已修复**：`RESET / DISCONNECTED / SUSPEND / RESUME / CONFIGURED` 均推进 `g_usb_session_gen`，看门狗检测到代次变化即重置基准并重新等待帧号推进。 |
| **W06** | **P2** | `usbd_ftdi.c` | `SET_CONFIGURATION(0)` 清零 `g_usbd_core[0].configuration` 但不发回调，导致 `g_usb_configured` 残留 [F]。 | **已修复**：同时校验 `g_usb_configured && usb_device_is_configured(0)` 及 `g_usb_suspended \|\| usb_device_is_suspend(0)`。 |
| **W07** | **P2** | `usbd_ftdi.c` | RV32 上 `volatile u64` 时间戳在 ISR 与主循环间非原子读写 [F]。 | **已修复**：看门狗统一使用 32 位 `uint32_t` 毫秒时间戳与无符号差值。 |
| **W08** | **P2** | `usbd_ftdi.c` | `BKP_DR3` 先写计数后写快照，缺饱和保护。 | **已修复**：先写 `DR4/DR5`，再饱和递增 `DR3`（上限 `0xFFFF`），最后递增 `DR6`；启动初始化预开 `PWR/BKP` 时钟避免在 EP0 ISR 改写 `RCC`。 |
| **诊断口** | **新增** | `usbd_ftdi.h/.c` | `wlink dump` 查 `BKP` 会反向诱发 USBHS 停帧。 | **已新增**：通过 `FT_ReadEE(0x5A10..0x5A14)` 无侵入回读 `DR3/DR4/DR5/DR6/spi_tmo`，`FT_WriteEE(0x5A1F, 0xC1EA)` 在主循环清零。 |

- **实机验证闭环（`tests/test_usbhs_wdg_diag.py --sn 1549C1A --wlink-dev 0 --mode test-budget`）**：
  - 清零前首读证实此前两轮注入已正确累计至 `wdg_cnt=2, last_frame=0x80FC`；执行 `FT_WriteEE(0x5A1F, 0xC1EA)` 后 5 项全部归零。
  - **注入 #1**：`4.42 s` 自动重枚举恢复，`FT_ReadEE` 回读 `wdg_cnt=1, last_frame=0x423B, last_stat=0x1021, budget=1, spi_tmo=0` **PASS**。
  - **注入 #2**：`4.56 s` 自动重枚举恢复，`FT_ReadEE` 回读 `wdg_cnt=2, last_frame=0x0014, last_stat=0x1021, budget=2, spi_tmo=0` **PASS**。
  - **注入 #3（预算耗尽 `budget=2`）**：等待 `6.75 s` **未触发自动复位**（有效阻止重连风暴）；手工 `wlink -d 0 reset` 后回读 `wdg_cnt=2, budget=2` 保持一致 **PASS**。
  - 同步通过 `tests/test_usb_mpsse_suite.py --sn 1549C1A` 全项（0.73 s **ALL PASS**）与 `19E80DA` 升级验证。

### 7.3 看门狗覆盖范围与局限 [F]
- **可覆盖**：已枚举并观测到活动帧后出现 `FRAME_NO` 停走且未进入 `SUSPEND`/`BUS_RESET` 的故障。
- **不覆盖**：上电从未完成枚举、配置后首帧即冻结、`FRAME_NO` 正常但单个业务端点或 CherryUSB Core 死锁、主循环卡死（由 Bootloader 12.8 s `IWDG` 兜底）。

### 7.4 边界、溢出与并发核对记录 [F]
- **时间差与计数器防回绕**：`now = (uint32_t)time_ms` 全部采用无符号 32 位模减（跨 49.7 天回绕安全，RV32 单次加载低 32 位原子）；`g_usb_session_gen` 仅用 `!=` 比较；`BKP_DR3` 与 `0x5A14`（`g_jtag_spi_tmo_cnt`）均做 16 位饱和（上限 `0xFFFF`）；`BKP_DR6` 受 `XLINK_USBHS_WDG_MAX_BUDGET (2U)` 封顶；`s_freeze_cnt` 恒定在 `0..60`。
- **ISR 竞态兜底**：若主循环读取 `now` 后、USBHS ISR 更新 `g_usb_event_ts_ms` 造成 1 ms 级倒挂，每次事件回调均递增 `g_usb_session_gen`，触发前的二次复核（`g_usb_session_gen != gen`）会立即拦截并重置 `s_freeze_cnt`。
- **`FT_WriteEE(0x5A1F, 0xC1EA)` 异步清零窗口**：为避免在 EP0 ISR 中直接操作 `PWR`/`BKP` 写寄存器，清零动作延迟到主循环 `ftdi_usbhs_sof_wdg_poll()` 执行（排在 50 ms 采样节流之前，通常 < 1 ms 完成）；上位机清零后建议间隔 ≥ 20 ms 再回读 `0x5A10..0x5A14`（测试脚本留 100 ms）。
- **SPI 其余短包路径取舍**：`ftdi_mpsse.c` 仅对屏蔽了 `USBHS_IRQn` 的 36 MHz 2-in-flight 短包流水线加入有界超时与异常恢复；`9~18 MHz` 与 `rx_buf == NULL` 两条分支不屏蔽 `USBHS_IRQn` 且属 JTAG 热路径，不额外引入逐字节超时开销，由 `IWDG` 兜底极端硬件异常。

---

## 8. 后续根因隔离与长期观测方案

### 8.1 线上无污染长期观测（推荐立即执行）
- 正常使用 `XL1549C1W` / `XL19E80D` 时**不接 `WCH-LinkE`**。
- 若再次发生自然卡死，先观察 6 s 内设备是否自动重枚举恢复；恢复后直接运行 `python tests/test_usbhs_wdg_diag.py --sn 1549C1A --mode read` 通过 `FT_ReadEE(0x5A10..0x5A14)` 无侵入读出 `BKP_DR3/4/5/6` 与 `spi_tmo`（全程不碰 `wlink`）。

### 8.2 根因隔离实验矩阵（如需彻底结案硬件/主机责任边界）
1. **总线 SOF 实测（最高优先级）**：在主机与 CH32V307 之间串联 **USB 2.0 HS 协议分析仪**（普通低速逻辑分析仪无法可靠解码 480 Mbps HS），同时在 MCU 侧用独立 GPIO 输出心跳。若总线 SOF 持续存在而 `FRAME_NO` 停走，则实锤设备侧接收/PHY 异常；若总线 SOF 已停止，则归因主机/Hub 链路。
2. **调试器 `halt` 隔离**：对比 `仅 attach/detach`、`纯 halt/resume（不同时长 1/10/100/500 ms，不读外设）`、`dump SRAM`、`固件内短时关 USBHS_IRQn` 四组实验，区分 CPU 停摆时长与调试模块（DM/SDI）硬件副作用。
3. **纯净局部恢复对照**：在修复 `Delay_Ms` 破坏 `SysTick`（改用忙等或补调 `reset_timer()`）并完整复位 CherryUSB Core + `epx_tx_data_toggle[]` 后，复测局部软恢复能否触发主机重新枚举，并记录冷启动各阶段 `HOST_CTRL` 由 `0x10` 变为 `0x50` 的精确时刻。
