# AG32VF303 200 MHz PLL SWD 极限速率测试工程

用于验证 **AGM AG32VF303** 在从默认 `10 MHz HSI` 切换至 **`200 MHz PLL`（8 MHz 外部 HSE 晶振）** 后，SWD 最高稳定时钟频率与 SRAM/Flash 烧录吞吐的提升幅度，以定性区分“AG32 低频 HSI 内部跨时钟域瓶颈”与“XLink CMSIS-DAP 物理层实现”。

## 文件说明

- `platformio.ini`：AgRV PlatformIO 工程配置（`board = agrv2k_303`，`framework = agrv_sdk`，`logic_compress = true`）。
- `pll_test.ve`：最小逻辑约束（`SYSCLK 200` + `HSECLK 8`，不绑定多余外部引脚，0 LUT / 1 PLL）。
- `src/main.c`：上电调用 `SYS_SwitchPLLClock(SYS_HSE_BYPASS_OFF)` 切换至 200 MHz PLL，并将 `SYS_GetSysClkFreq()` / `SYS->CLK_CNTL` 写入全局观察变量，同时在主循环自增 `g_pll_heartbeat`。

## 编译命令

```powershell
$env:PLATFORMIO_CORE_DIR = "D:\MyPrograms\InstalledProgram\AgRV_pio\AgRV_pio"
pio run -t buildlogic
pio run
```

编译产物：
- 压缩逻辑位流：`.pio/logic/pll_test.bin`（8 MHz HSE → 400 MHz VCO → 200 MHz PLL）
- MCU 固件：`.pio/build/release/ag32vf303_pll_test.bin`（1,540 B）
