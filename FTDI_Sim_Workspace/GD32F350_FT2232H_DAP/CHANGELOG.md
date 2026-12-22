# Changelog — GD32F350_FT2232H_DAP

本文件记录 `GD32F350_FT2232H_DAP`（GD32F350G8 FT2232H JTAG + WinUSB CMSIS-DAP v2 二合一固件）的完整开发、优化与实机验证演进历史。

---

## [v1.2.0] - 2026-12-22

### Fixed
- **根治 15/30 MHz FPGA Bitstream 烧录偶发 `CRC_ERROR` / `DONE PIN is not HIGH`** (`c4abb22`):
  - **`User/usbd_ftdi/usbd_ftdi.c`**：在 `ftdi_timer_handle()` (`#ifdef BOARD_GD32F350G8`) 中，当 `jtag_resp_size <= 2`（无待发 TDO 数据）且 `EP2 OUT` 仍在忙（`jtag_out_full[0] || jtag_out_full[1] || m_state != MPSSE_IDLE`）时，顺延推迟空 2B `STATUS_WORD` 的 `EP1 IN` 提交。彻底消除 2 MB `0x19` 高速码流冲刷期间 GD32F350 1.25 KB 单口共享 FIFO SRAM 的 IN/OUT 并发碰撞。
  - **`User/usbd_ftdi/ftdi_mpsse.c`**：在 `spi1_dma_burst()` 的 TX-only 路径末尾补齐 `while ((SPI_STAT(SPI0) & SPI_STAT_TBE) == 0U) {}` 后再等 `SPI_STAT_TRANS == 0U`（对齐 CH32 `TXE -> BSY` 规范），消除 USBFS ISR 抢占窗口下的尾字节截断风险。
  - **跨平台结论**：两项修复均属 GD32F350 应用层特有问题（CH32V307 使用独立 DMA USBHS 且 `ftdi_mpsse.c` 原本已做 `TXE -> BSY`；`CherryUSB_Fork` 无需 PR）。

### Added & Verified
- **Vivado 2023.1.1 Hardware Manager 30 MHz 全链路回归** (`c143dbb`, `scripts/test_vivado_boot_device.tcl`):
  - `program_hw_devices` (`ax7010hardware_mini.bit`, 2,083,854 B @ 30 MHz)：PASS，耗时 **`2,319 ms` (`877.5 KiB/s`)**，`DONE_PIN = 1, CRC_ERROR = 0`。
  - `boot_hw_device`（Boot from Configuration Memory Device）：PASS，耗时 **`260 ms`**，`CRC_ERROR = 0`。
  - `xsdb fpga -f` 30 MHz 连续 5 次下载压测：**5/5 PASS**（`2,324–2,999 ms`，**`679–875.7 KiB/s`**）；6 MHz (`203.6 KiB/s`) / 15 MHz (`491.4 KiB/s`) 全部 PASS。
  - 底层 D2XX 复测：512 KB `0x39` 全双工 BYPASS @ 6/15/30 MHz **0 误码**（30 MHz **`450.0 KiB/s`**）；2 MB `0x19` 纯发 6/15/30 MHz 各 3 轮 **9/9 PASS**（30 MHz **`930.5 KiB/s`**）；DWC2 异常计数 `g_out_discard_bytes = 0`, `g_in_recov = 0`。
- **Zynq-7020 真实 QSPI Flash 30 MHz 闭环与双口 Flash 并发回归** (`scripts/test_zynq7020_qspi_gd32.tcl`):
  - `71CCCBA` → `xc7z020` (`0x23727093`) + Winbond `W25Q256` (`0x1940EF00`, 32 MB) @ 30 MHz：4 KiB 备份 (`2,509 ms`) → 擦除查空 (`86 ms`) → 写入校验 (`2,717 ms / 2,463 ms`, 0 误码) → 还原全通。
  - **双口重负载真并发**：`71CCCBA` 30 MHz Zynq-7020 QSPI Flash 4 KiB 全流程擦写校验与 `GD71CCCBW` 连续 4/4 轮 STM32G031 4 KiB Flash 擦写同时运行 0 误码通过；`verify_dual_jtag_swd.py` 20/20 + 20/20 (`0.38 s`) PASS。
- **完整开发文档与变更日志**：新增 `README.md`、`docs/DESIGN.md`、`CHANGELOG.md`，并清理 `build_options.cmake` 中过时的 `GD32_SYSCLK_MHZ=96` 注释。

---

## [v1.1.0] - 2026-12-22

### Added & Optimized
- **移植 CH32 MPSSE 快路径与 SWD 零延迟展开** (`fa56991`):
  - **JTAG MPSSE (`User/usbd_ftdi/ftdi_mpsse.c`)**：移植 `sck_only`（仅切 `PA5+PA6` 到 AF0，保持 `PA7` 为静态 GPIO 零毛刺）、`0x4B` 内联快路径与 Run-Test/Idle `SPI0` 硬件合并；`xsdb` PS OCM 4 KiB 读速提升至 **6 MHz `60.6 KiB/s` (+42%)**、**15 MHz `63.5 KiB/s` (+49%)**。
  - **SWD 物理层 (`User/dap/dap_phy_gd32f350.c`)**：新增零延迟展开 `swd_transfer_fast()` 并保留写后 `>= 2` idle 周期；STM32G031 上 OpenOCD SRAM 写提至 **`215.7 KiB/s` (+44%)**、64 KiB Flash 读提至 **`217.6 KiB/s` (+51%)**，pyOCD 写 `180.1 KiB/s` (+29%)、读 `183.8 KiB/s` (+41%)，1–36 MHz 扫频与 400 KiB 连续压测 0 误码。
  - **WinUSB DAP 单口 FIFO 加固 (`User/board_cfg.h`, `User/dap/dap_transport_usb.c`, `User/gd32_platform.c`)**：默认 `DAP_PACKET_COUNT = 1U`（严格半双工 1-in-flight）、队列临界区加 `PRIMASK` 锁、接入 `g_ms_tick` 与 `usbd_dwc2_in/out_recover(0)`。
  - 新增 `scripts/test_zynq_fpga_dl.tcl`。

---

## [v1.0.1] - 2026-12-21

### Changed & Optimized
- **默认系统主频升级至 120 MHz** (`64f874d`): 将 `User/board_cfg.h` 中默认 `GD32_SYSCLK_MHZ` 从 `96U` 调整为 `120U`（`PLL / 2.5 = 48 MHz` 精确 USBFS 时钟，`SPI0 / 4 = 30.0 MHz` 精确命中 Vivado 标准挡位）。
- **多挡主频支持与 SPI0 流水线 + `0x8F` 硬件突发** (`cae69cc`):
  - `User/gd32_platform.c` 与 `build_options.cmake` 新增 `GD32_SYSCLK_MHZ`（`96 / 120 / 144 / 168 MHz`）编译开关。
  - `spi1_dma_burst()` 改为预填双缓冲流水，并将 `0x8F` 接入 `SPI0` 硬件突发。

---

## [v1.0.0] - 2026-12-21

### Added
- **GD32F350G8 自包含二合一工程首次点亮与全量实板验证** (`f54f77c`):
  - 实现 4 物理端点 (`EP0–EP3`) + 320-word (1,280 B) FIFO 静态分配方案，在官方 `ftdibus.sys` + Windows 免驱 `WINUSB.SYS` 下同时枚举 `MI_00` JTAG (`0x81/0x02`)、`MI_01` 哑巴占位 (`0x83`/虚 `0x04`，关闭 VCP)、`MI_02` CMSIS-DAP v2 (`0x01/0x82`)。
  - 统一 QFN28 引脚映射：`PA4–PA7` JTAG、`PB5–PB7` SWD、`PB0` LED、`PA13/PA14` 保持原生调试口不复用。
  - 完成 8 KB SRAM 瘦身（`heap=0`, `stack=1 KB`, `EP_NUM=4`, 无 stdio），并在 Zynq XC7Z010 + STM32G031 实板上通过 JTAG + SWD 100 轮真并发压测。
