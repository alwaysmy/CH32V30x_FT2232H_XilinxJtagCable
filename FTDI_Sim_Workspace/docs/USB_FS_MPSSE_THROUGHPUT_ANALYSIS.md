# USB 1.1 Full-Speed Bulk 与 FTDI MPSSE 协议效率及理论吞吐上限分析

> 日期：2026-12-21  
> 背景：复核 GD32F350（USBFS 12 Mbps）与 CH32V307（强制 FS 模式）在 FTDI FT2232H MPSSE 仿真下的极限吞吐，修正此前报告中“~950 KB/s 为 USB 1.1 Full-Speed 物理天花板”的不严谨表述。  
> 单位约定：`KB/s = 1,000 B/s`，`KiB/s = 1,024 B/s`。

---

## 1. USB 1.1 Full-Speed 物理层与裸 Bulk 协议上限

### 1.1 帧时间预算
- 线缆速率：$12\text{ Mbps} = 12,000\text{ bits/ms} = 1,500\text{ byte-times/ms}$。
- 每 1 ms 帧由 1 个 **SOF** 包起头：Sync (8b) + PID (8b) + Frame# (11b) + CRC5 (5b) + EOP (3b) + IPD (~5–10b) $\approx 40\text{–}45\text{ bits/ms}$，剩余有效预算约 **11,955–11,960 bits/ms**。

### 1.2 单次 64 B Bulk 事务开销
一次完整的 64 B Bulk OUT 或 IN 事务包含 3 个包（Token + DATA + Handshake）：

| 组成 | 未填充比特数 | 说明 |
| :--- | :---: | :--- |
| Token (IN/OUT) | 35 bits | Sync(8) + PID(8) + ADDR(7) + ENDP(4) + CRC5(5) + EOP(3) |
| DATA0/DATA1 (64 B) | 547 bits | Sync(8) + PID(8) + Payload(512) + CRC16(16) + EOP(3) |
| Handshake (ACK) | 19 bits | Sync(8) + PID(8) + EOP(3) |
| **未填充小计** | **601 bits** | — |
| 包间间隔 (IPD) | ~9 bits | 3 段最小总线转向/间隔（规范允许 2–6.5 bit-times/段） |
| NRZI Bit-Stuffing | ~4.5 bits（随机数据均值） | 随机均匀分布下 Markov 稳态填充率约 **0.794%**（最坏全 `1` 载荷为 **16.67%**，约 +89 bits） |
| **单事务典型总长** | **~614.5 bits** | 最坏全 `1` 填充时约 **699 bits** |

### 1.3 裸 Bulk 理论物理上限 vs 实际主机调度带
- **USB 规范硬上限（理论极限）**：
  $$\lfloor 11,955 / 614.5 \rfloor = \mathbf{19\text{ transactions/ms}}$$
  $$19 \times 64\text{ B} \times 1000 = \mathbf{1,216.0\text{ KB/s}} \quad (\mathbf{1,187.5\text{ KiB/s}})$$
  > 20 次事务即使零 bit-stuffing 也需要 $20 \times 601 = 12,020\text{ bits} > 12,000\text{ bits}$，在物理上不可能成立。
- **最坏 Bit-Stuffing 下界（全 `0xFF` 载荷）**：
  $$\lfloor 11,955 / 699 \rfloor \approx \mathbf{16\text{–}17\text{ transactions/ms}} \Rightarrow \mathbf{1,024.0\text{–}1,088.0\text{ KB/s}} \quad (\mathbf{1,000.0\text{–}1,062.5\text{ KiB/s}})$$
- **现代 xHCI 主机实际调度带**：
  受主机控制器帧末保护带（frame-end guard band）、单端点队列深度、微帧拆分/Hub TT 开销影响，Windows/Linux xHCI 实测通常落在 **16–18 pkt/ms**：
  $$\mathbf{1,024\text{–}1,152\text{ KB/s}} \quad (\mathbf{1,000\text{–}1,125\text{ KiB/s}})$$
- **关于“~950 KB/s”的勘误**：
  `950 KB/s` 对应约 **14.8 pkt/ms**，属于早期 UHCI/OHCI、Hub TT 或单 URB 同步轮询下的保守工程经验值，**并非** USB 1.1 FS 的物理/协议天花板（1,216 KB/s）。

---

## 2. FTDI MPSSE 协议层开销与理论吞吐

### 2.1 纯发送模式（`0x19` Clock Data Bytes Out）
- **命令头开销**：单条 `0x19` 指令支持最多 65,536 B（`lenL/lenH = 0xFFFF`），命令头 3 B，占比仅 $3 / 65,539 \approx 0.0046\%$，可忽略。
- **FTDI 状态回包开销**：FTDI 固件按 Latency Timer（默认 16 ms；若设为 1 ms 则每帧 1 次）向主机发送 1 个 2 B modem/line status IN 包（约 114 bits）：
  - Latency = 16 ms：占总线带宽 $114 / (16 \times 12,000) \approx 0.059\%$。
  - Latency = 1 ms：占总线带宽 $114 / 12,000 \approx 0.95\%$。
- **纯发送理论上限**：
  - 19 pkt/ms 规范极限：**1,215.9 KB/s (1,187.4 KiB/s)**
  - xHCI 16–18 pkt/ms 实用带：**1,024–1,152 KB/s (1,000–1,125 KiB/s)**

### 2.2 全双工模式（`0x39` Clock Data Bytes In and Out）
USB 1.1 FS 为**半双工**总线，全双工 MPSSE 需要在同一条 12 Mbps 线上同时承载 **OUT 数据包** 与 **IN 回传包**：
- **OUT 方向**：每包 64 B 纯写载荷（命令头 3 B/64 KiB 可忽略）。
- **IN 方向**：FTDI 协议规定每个 Bulk IN 包前 2 字节固定为 Modem/Line Status（如 `0x32 0x60`），因此每个 64 B IN 包仅携带 **62 B** 有效读载荷。
- **稳态包数比例**：每发送 1 个 64 B OUT 包，需要回传 $64 / 62 = 1.03226$ 个 64 B IN 包。
- **调和平均单事务有效载荷**：
  $$B_{\text{eff}} = \frac{64 \times 62}{64 + 62} = \frac{3968}{126} \approx \mathbf{31.4921\text{ B/tx}}$$
  > 注：全双工吞吐按单向有效字节流计（即同时完成 1 B 写 + 1 B 读记作 1 B 全双工吞吐，与 `ftdi_bench` 口径一致）。
- **全双工理论上限**：
  - **19 pkt/ms 规范物理上限**（约 9.35 OUT + 9.65 IN）：
    $$19 \times 31.4921 = \mathbf{598.35\text{ KB/s}} \quad (\mathbf{584.33\text{ KiB/s}})$$
  - **xHCI 实用调度带（16 / 17 / 18 pkt/ms）**：
    - 16 pkt/ms：**503.9 KB/s** (492.1 KiB/s)
    - 17 pkt/ms：**535.4 KB/s** (522.8 KiB/s)
    - 18 pkt/ms：**566.9 KB/s** (553.6 KiB/s)

---

## 3. 实测对比与协议效率评估

| 平台 / 场景 | 实测吞吐 | 折合 USB 包速率 | 相对 19 pkt/ms 规范上限 | 相对 xHCI 16–18 pkt/ms | 关键瓶颈 |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **GD32F350 纯发 (`0x19`, 120 MHz / 30 MHz, `c4abb22`)** | **952.8 KB/s** (930.5 KiB/s) | 14.89 pkt/ms | **78.36%** | 82.7%–93.1% | 推迟空 2B EP1 IN 碰撞后超越 CH32 强制 FS；实际 2 MB FPGA `.bit` 下载达 **877.5 KiB/s** |
| **GD32F350 纯发 (`0x19`, 早期 96 MHz 基线)** | 844.5 KB/s (824.7 KiB/s) | 13.20 pkt/ms | 69.45% | 73.3%–82.5% | 优化前基线（仅作对照保留） |
| **GD32F350 全双工 (`0x39` 真 Zynq BYPASS)** | **522.3 KB/s** (510.1 KiB/s) | 16.59 pkt/ms | **87.30%** | **92.1%–103.7%** | **基本打满 xHCI 全双工实用调度带宽**（硬件 SPI0 30 MHz 几乎零等待） |
| **CH32V307 强制 FS 纯发 (`0x19`)** | **934.9 KB/s** (913.0 KiB/s) | 14.61 pkt/ms | **76.88%** | 81.2%–91.3% | USBHS 强制 FS + SPI1 DMA 流水效率 |
| **CH32V307 强制 FS 全双工 (`0x84+0x39` 环回)** | **267.1 KB/s** (260.8 KiB/s) | 8.48 pkt/ms | **44.64%** | 47.1%–53.0% | `0x84` 环回标志触发 `!(m_ctrl & CTRL_LOOPBACK)`，**禁用硬件 SPI1+DMA 退回 Bit-Bang** |

---

## 4. 给 CH32V307 (`App`) 的后续优化与测试建议

1. **修正全双工基准测试方式**：`TEST_REPORT.md` 中强制 FS 全双工测的是内部环回（`0x84 + 0x39`），受 `ftdi_mpsse.c` 中 `!(m_ctrl & CTRL_LOOPBACK)` 约束掉回了软件 Bit-Bang。建议改为真实外部 BYPASS 链路（不启用 `0x84`）复测，或在 `CTRL_LOOPBACK` 分支增加快速环回路径。
2. **`0x8F`（`MPSSE_CLK_N_BYTE_NO_DATA`）接入硬件 SPI+DMA（已合入 CH32V307 `App`）**：CH32V307 `App/User/usbd_ftdi/ftdi_mpsse.c` 已实现 `0x8F` 走 `spi1_dma_burst(..., sck_only=1)`，GD32F350 侧亦已同步对齐。
3. **更新 `docs/TEST_REPORT.md` 理论上限口径**：将原 `~950 KB/s 理论上限` 修正为 `1,216 KB/s（USB 1.1 FS 19 pkt/ms 规范上限）/ 1,024–1,152 KB/s（xHCI 实测调度带）`。
