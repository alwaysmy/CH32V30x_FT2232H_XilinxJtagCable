# CH32V305/CH32V307 FT232H/FT2232H 仿真器重构、提速与稳定性计划

## 1. 目标范围与架构约束
- **目标芯片**：CH32V305 / CH32V307 共用一套代码（RAM 预算严格控制在 32 KB 以内；Flash 兼容 305 的 128 KB 零等待区与 307 的 256 KB 零等待区）。
- **目标仿真形态**：同一工程通过编译配置支持 **FT232H（单通道 MPSSE/JTAG）** 与 **FT2232H（双通道：Ch A MPSSE/JTAG + Ch B UART）**。
- **后期移植预留（非当前重点）**：GD32F350（USBFS 12 Mbps，64 B 包，4 双向端点，APB1/APB2 54 MHz，GPIO_AFSEL0/1）仅保留 HAL/PHY 边界解耦；若端点不足以兼容 D2XX 双通道，则 GD32F350 仅做单通道 FT232H。
- **USB 协议栈**：
  - `App`：使用用户自维护的 `CherryUSB_Fork`（`App/third_party/CherryUSB`，已含 `ch32hs` PORT-01~07 修复）。不考虑 TinyUSB。后续验证有效的 CherryUSB 补丁将单独整理文档并提 PR 回用户的 fork。
  - `Bootloader`：保持 WCH 官方 IAP 协议栈；主入口为 App 通过 USB EP0 Vendor 请求（`SIO_JUMP_BOOTLOADER_REQUEST`）触发，物理按键/IO 拉低仅作为兜底。
- **验证硬件**：`PMODMaster_CH32V30x_20260405`（U1 = CH32V307RCT6，板载 WCH-Link，BOOT0 已修正）：
  - **J103（SPI1 + USART2）**：`PA4=TMS (Pin1)`、`PA7=TDI/SPI1_MOSI (Pin2)`、`PA6=TDO/SPI1_MISO (Pin3)`、`PA5=TCK/SPI1_SCK (Pin4)`、`GND (Pin5/11)`、`PB0=TRST/SRST (Pin7)`、`PB1=调试触发脚 (Pin8)`、`PA2=USART2_TX (Pin9)`、`PA3=USART2_RX (Pin10)`（当前测试期 PA2/PA3 先做硬件自环）。
  - **J7**：保留给板载 WCH-Link（SWCLK/SWDIO + USART1 调试串口）。
  - *注意*：`J105` 上 `PB14/PB15` 的原理图网络名与 CH32V30x 硬件 SPI2 MISO/MOSI 相反，故不选 SPI2。

## 2. 芯片与协议关键技术要点
- **CH32V30x SPI 时钟**：APB1/APB2 最高 144 MHz，寄存器 `BR=000`（`/2`）实际可跑 72 MHz（当前 JTAG/MPSSE 目标最高 30 MHz，按需分频即可，不追求极限 72 MHz）。DMA 通道：`SPI1_RX=DMA1_CH2`、`SPI1_TX=DMA1_CH3`；`USART2_RX=DMA1_CH6`、`USART2_TX=DMA1_CH7`。
- **Bootloader 跳转标志**：从现行的 `CalAddr = 0x08077FFC`（超出 305/307 零等待区且每次触发都要擦写 Flash）升级为 **`BKP_DRx` 备份寄存器**（`NVIC_SystemReset()` 下保持，无需擦写 Flash，305/307 通用）。
- **PFIC 中断与 HPE**：QingKe V4F HPE 深度 3 级，默认 4 级嵌套下安全；若启用 8 级嵌套需打开 `USB_CH32_USBHS_IRQ_SW_STACK`。
- **FTDI 协议与状态机**：
  1. **禁止 0 字节 ZLP**：Latency Timer 到期且 IN 环为空时，必须发 2 字节 `[MSR, LSR]` 状态包。
  2. **`0x87` (`SEND_IMMEDIATE`) 竞态**：若 `ep_in_busy == true`，必须锁存 `flush_pending = 1`，在 EP1 IN TX 完成回调中立即触发下一次发送，不能丢弃，否则 Vivado/OpenOCD 卡死或等满 255 ms。
  3. **`PURGE_RX (1)` / `PURGE_TX (2)` 语义与原子性**：`PURGE_RX` 清 Host→Device（OUT 环 + MPSSE 解析器），`PURGE_TX` 清 Device→Host（IN 环）；EP0 ISR 中只置 pending 标志，由主循环/安全边界执行清理并作废在途 IN 包，避免半条 opcode 状态错乱。
  4. **Efinity 兼容（无 `0x87` 行为）**：依赖正确的 Latency Timer 周期发包 + IN 环达到 510 B 立即合包发包，去掉原固件里靠延时凑时序的 hack。
  5. **SPI + GPIO 混合引擎边界**：
     - `0x2C` 需随 `TCK idle` 电平切换 SPI 模式：`idle=0` 用 Mode 1 (`CPOL=0, CPHA=1`)，`idle=1` 用 Mode 2 (`CPOL=1, CPHA=0`)。
     - 纯读命令（`0x20/24/28/2C`、`0x8E/8F`）保持 `TDI` 为 GPIO 推挽锁存原电平，不切 AF。
     - TMS 命令（`0x4A/4B/6A/6B`）先按 bit7 更新 `TDI` 锁存再走 bit-bang。
     - `0x9C/9D`（GPIOL1 停机时钟）走 GPIO bit-bang。
     - 每次退出 SPI 切回 GPIO 前必须等待 `TXE=1` 且 `BSY=0`，并同步 GPIO `OUTDR` 锁存值，避免切线瞬间产生毛刺。
  6. **Ch B 串口 120 MHz 波特率解码**：正确解析 `wIndex` 低字节通道号、bit9 (`0x0200`) 的 H 系列 120 MHz 标志、以及 3-bit 小数分频码。

## 3. 分阶段实施与 Debug 计划（经 GPT-6.3 Astra Low + DeepSeek V4.1 Flash 双审修订）

### 双审暴露的核心 P0 缺陷（先于提速根治）
1. **OUT 挂接长度与 MPS 解耦（最高嫌疑卡死根因）**：`ftdi_dev_cfg.h` 将 `RXBUFFER_SIZE=2048` 直接作为 `usbd_ep_start_read` 挂接长度；主机发恰好 512 B（尾含 `0x87`）后等读回，CherryUSB 因剩余 1536 B 未收满且无短包而不触发 OUT 回调，形成死锁。**改法**：USB OUT 单次挂接固定为当前端点 MPS（HS 512 B / FS 64 B），软件 OUT Ring 容量独立。
2. **`jtag_flush_resp()` 假超时真死锁**：`usbd_ftdi.c:318-325` 阻塞等待 50 ms，但 `time_ms` 仅靠主循环 `soft_timer_task()` 更新，阻塞时 `time_ms` 停走，主机停读 IN 即永久卡死。**改法**：彻底消除主循环阻塞等待，且 `time_ms` 改由硬件 SysTick/定时器直接读取。
3. **EP1 IN 缺少唯一提交者与缓冲所有权**：`jtag_write_busy` 从未置 1，Timer/`0x87`/缓冲满可并发覆盖同一 DMA 缓冲且 `usb_dc_usbhs.c` 无 busy 检查。**改法**：建立单一 IN 调度器 + 双缓冲/环所有权 + 代次号（generation）隔离旧回调。
4. **OUT ZLP 停收 + Bus Reset/SIO_RESET/Bitmode 未清解析器**：OUT 收到 0 字节包后未重挂；Reset 未复位 `m_state`/Ring，导致二次连接或重枚举后命令流失步。
5. **MPSSE 协议与调度缺陷**：`0x84` 环回未实现、`0x9C/9D` 未消费长度参数致失步、读边沿（`CF_RCLK_F`）未参与分派、现有 bit-bang 延时循环被注释掉导致 `0x86` 分频失效、`main.c:523` 仅在 `MPSSE_IDLE` 触发 Latency Timer 且每次 OUT 不断刷新 deadline 导致 Efinity 调度饥饿。
6. **Ch B 串口与 EEPROM 缺陷**：`cdc_uart.c:101-136` 回绕时 `ctx_rp=0` 可算出 `remain=-3` 传给 `memcpy` 造成内存破坏；`cdc_uart.c` 的 IDLE 与 DMA HT/TC 共用 `urx_hp` 存在并发重复搬运风险；`usbd_ftdi.c` 中 `SIO_READ_EEPROM` 误用 `wIndex`（应校验实际偏移语义）且 `SIO_SET_BAUDRATE` 对 `wValue==0` 除零；`cdc_uart.c:324` 的 DMA 标志位移位公式迁移到 DMA1_CH6/7 时需核对下标。
7. **Bootloader 完整性与复位时机**：`usbd_ftdi.c:464-475` 在 EP0 ISR 内直接写 Flash/延时复位（EP0 状态阶段未完）；`Bootloader/Ld/Link.ld` 需锁死 20 KB 上界；`BKP_DRx` 只存一次性进 Bootloader 请求，同时补充镜像完整性校验（防刷写中途断电跳入残缺 App）；移除 `main.c:549` EXTI 中断内 `Delay_Ms(5)`。

### 修订后的执行顺序：Step 0 → Step 1a → Step 1b → Step 2 → Step 3a → Step 3b（+ 独立 Step B）

- **Step 0（最小改动基线采样，可选快跑）**：在原固件上先补齐实时 USBHS 寄存器与主循环心跳诊断，抓一次原始 `direct244`/ILA 现场快照用于对照。
- **Step 1a（板级迁移 + USB 收发解耦）**：切到 `PMODMaster_J103`（`SPI1 + USART2` + `PB0` TRST/SRST + `PB1` 调试脚），落实 OUT 固定 MPS 挂接、EP1 IN 唯一提交者、硬件时间源非阻塞调度、OUT ZLP 恢复、Bus Reset/PURGE/SIO_RESET 代次隔离，并建立 32 KB RAM 静态预算表（`.map` 门禁）与 PFIC 优先级表（USBHS > USART2 DMA/IDLE 同级 > SPI1 DMA > 按键/日志）。
- **Step 1b（MPSSE 流式解析器 + GPIO 参考执行器 + 合成门禁）**：补齐 `0x84` 环回、完整读写边沿分派、`0x86` 分频、`0x9C/9D` 参数消费、ADBUS4 (`PB0`) 读写、独立于 `MPSSE_IDLE` 的 Latency Timer（以首字节入队时间计）；主机脚本跑通 OUT/IN 边界（509/510/511/512/513/1024 B、ZLP、跨包 opcode/len、非法指令、65536 B、无 `0x87`、500 ms 停读恢复）。
- **Step 2（GPIO 模式真实工具回归）**：用纯 GPIO 参考执行器跑通 Vivado 识别/烧录/VIO/ILA 与 Efinity，先 100% 排除 USB/协议/状态机层问题；若暴露 `CherryUSB` 底层问题则单独沉淀补丁准备提 PR。
- **Step 3a（SPI1 + DMA1_CH2/CH3 混合提速与 5 项回归）**：
  - 明确 144 MHz 分频策略（`/2=72, /4=36, /8=18, /16=9 MHz`）：**默认向下取整不超过请求频率**（不可将 30 MHz 映射到 36 MHz），并分别记录请求/实际频率；超过 65535 B 时分段保持连续；先启 RX CH2 再启 TX CH3，纯写排空 RX 防 OVR，纯读发 dummy TX 且保持 TDI 锁存；DMA TC 后等 `TXE=1 && BSY=0` 再切回 GPIO。
  - 门禁：GPIO 与 SPI 输出逐位一致、逻辑分析仪确认无切线毛刺，通过 Vivado 识别/烧录/VIO/ILA (>=10 min)/Efinity 5 项回归。
- **Step 3b（USART2 PA2/PA3 自环 → 双通道并发压测）**：修复 `cdc_uart.c` 负数 `memcpy` 与 IDLE/DMA 并发消费，先在 `J103` Pin 9/10 (`PA2 <-> PA3`) 自环跑通 9600~3 Mbps 双向零误码，再进行 Ch A ILA + Ch B 串口满载并发压测。
- **Step B（Bootloader 独立闭环，可在 Step 1a 后并行）**：锁紧 Bootloader Link.ld 到 20 KB、迁移 `BKP_DRx` 一次性进 BL 标志、EP0 状态阶段完成后在主循环执行复位、补齐 IAP 地址上界检查与镜像完整性校验（断电可恢复）。


## 4. 后续演进：自研 WCH-LinkE（RV + SDI）共存规划与 CH32V305 资源预算

### 4.1 WCH-LinkE（仅 RV + SDI）同机常驻共存方案
- **定位与驱动路线**：采用自研 WCH-LinkE（仅保留 RISC-V + SDI 调试通道）实现，**不追求兼容官方 `1A86:8010/8012` VID/PID**，而是绑定自定义 USB 接口 + 自维护 OpenOCD 分支驱动。因此可与 FTDI（FPGA JTAG）及 CMSIS-DAP v2（ARM SWD）在单颗 CH32V305/307 上**同机常驻共存**，直接适配 CH32 + FPGA 混合开发板。
- **CH32V305/307 USBHS 硬件端点约束（实测确认为 16 组：`UEP0 ~ UEP15`）**：
  - 官方数据手册 `CH32V307DS0.PDF`（V3.8 §2.5.22）与应用手册 `CH32FV2x_V3xRM.PDF`（V2.5 §22.2.2）均确认设备模式提供 `UEP0..UEP15` 共 **16 组双向端点**（早期 V2.x 手册曾误标为 8 组）；`CH32V307RCT6`（`XL1549C1W`）实板将 CMSIS-DAP v2 挂到 `EP9 (0x09/0x89, MPS=512)` 连续 500 次 Bulk 双向收发 `46.1 ms`（`10,841 pkt/s`）零错误通过，同时 `EP1/EP2` MPSSE 回归全绿。
  - 当前三接口已占：`EP0`（控制）、`EP1 IN / EP2 OUT`（FTDI Ch A JTAG）、`EP3 IN / EP4 OUT`（FTDI Ch B UART）、`EP5 IN/OUT`（CMSIS-DAP v2 WinUSB）。
  - 剩余硬件端点：`EP6 ~ EP15`（10 组双向端点），即便演进为 **FT4232H（`EP1..EP8`）+ CMSIS-DAP v2（`EP9`）+ WCH-LinkE（`EP10`）** 也仍有 5 组富余。
  - **共存/取舍策略**：
    1. **方案 A（四接口全量常驻）**：自研 WCH-LinkE（RV+SDI）收口为 1 对 Bulk 端点（`EP6 IN/OUT`，或 FT4232H 形态下的 `EP10 IN/OUT`），与 FTDI + CMSIS-DAP v2 硬件无冲突共存。
    2. **方案 B（按板型 RAM 预算裁剪）**：CH32V305 真正瓶颈是 32 KB SRAM 而非端点数，可通过编译开关灵活裁剪——例如 `FT232H（单 JTAG）+ WCH-LinkE + DAP`（释放 Ch B UART 的 ~13 KB RAM），或 `FT2232H + WCH-LinkE`（释放 DAP 的 ~8 KB RAM）。

### 4.2 CH32V305（32 KB RAM）资源优化与裁剪 Trade-off
- **已落地的零损失优化（无功能/性能副作用）**：
  - `USB_NOCACHE_RAM_SECTION` 置空：CH32V305/307（QingKe V4F）无 D-Cache，所有 USB DMA 缓冲归入 `.bss`（自动清零，Flash 直降 `16.6 KB`）。
  - `CONFIG_USB_MEMCPY_DISABLE` + `led_status.c` 32 位时间戳除法：消除 3 份 `usb_memcpy.isra.0` 及 `__udivdi3`/`__umoddi3`（Flash 再降 `~3.1 KB`）。
  - `USB_NUM_BIDIR_ENDPOINTS = 16`：对齐 CH32 USBHS 硬件 16 端点（`UEP0..UEP15`），较 8 端点配置仅多占 `328 B` `.bss`（CH32V305 32 KB RAM 仍有余量）。
  - 链接脚本按板型拆分：`PMODMASTER` 使用 `App/Ld/Link_V307_64K.ld`（`236K Flash / 64K RAM`），`A7_CH32V305` 保持 `App/Ld/Link.ld`（`108K Flash / 32K RAM`）。
- **CH32V305 32 KB RAM 进一步裁剪旋钮（接入 WCH-LinkE 时按需启用，收益与代价对照）**：

| 宏配置旋钮 | 建议调整 | 节省 RAM | 代价 / 副作用（Trade-off） |
|---|---|---|---|
| `CONFIG_USBDEV_REQUEST_BUFFER_LEN` | `512 → 256` | `256 B` | EP0 单次控制传输缓冲上限降至 `256 B`；当前最大描述符为 MS OS 2.0（`~178 B`）够用，但后续若接入 WCH-LinkE 后复合配置描述符 + MS OS 2.0 描述符超过 `256 B` 就会截断，需同步核算长度 |
| `DAP_PACKET_COUNT` | `8 → 4` | `4,096 B` | CMSIS-DAP v2 异步流水深度减半：`pyOCD`（基本同步）几乎无感，但原生异步 WinUSB / 高并发 `QD=8` 吞吐在主机调度抖动时更容易出现管线饥饿，峰值速率预计小幅回落（约 5%~15%） |
| `UART_IN_RING_CNT` | `8 → 4` | `2,048 B` | Ch B UART USB IN 待发队列由 `4 KB` 减为 `2 KB`：在 `<= 3 Mbps` 单发或轻度并发下无影响，但在 `6 Mbps` + JTAG/SWD 三路满载并发且主机读 IN 偶发延迟（>3 ms）时，抗抖动余量减半，更容易反压到 RX DMA 环 |
| `UART_RX_DMA_SIZE` | `8192 → 4096` | `4,096 B` | USART2 RX 循环 DMA 吸收窗口减半（`6 Mbps` 下满缓冲时间由 `13.6 ms` 降至 `6.8 ms`）：若主机连续阻塞超过 ~6 ms 或其他高优先级热路径长时间占用 CPU，高波特率（`4.5~6 Mbps`）下可能触发 RX 绕回覆写丢字节；`<= 2 Mbps` 下余量依然充裕（`>= 20 ms`） |

### 4.3 暂缓项与 Bootloader 差异备忘
- **明确不计划支持**：CMSIS-DAP SWO、CMSIS-DAP JTAG 模式、FTDI EEPROM 写入。
- **暂缓实测项**：USB Suspend/Resume 低功耗路径、12 路扩展 MPSSE GPIO（当前默认关闭）、IAP 刷写中途断电故障注入。
- **Bootloader 与 EmoeDAQ IAP 对照备忘**：`bl_start_iwdg_armor_a()` 已对齐 EmoeDAQ 补齐 `RCC_LSICmd(ENABLE)` 与 `LSIRDY / PVU / RVU` 带超时等待；升级脏标记维持现有 `BKP_DR2` 方案不改，已知差异记录如下——EmoeDAQ 将 `UPGRADE_DIRTY_NUM` 落盘在 Flash（刷写中途冷拔 USB 掉电仍保留），XLink 存在备份域（无 VBAT 时冷断电会丢失脏标记，依赖装甲 A IWDG + 3-strike 兜底）。
