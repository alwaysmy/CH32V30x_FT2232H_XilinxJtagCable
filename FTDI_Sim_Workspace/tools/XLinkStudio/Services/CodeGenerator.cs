using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;

namespace XLinkStudio.Services;

public sealed class MpssePinConfig
{
    public string SignalName { get; set; } = string.Empty;  // e.g. "ADBUS4"
    public string MacroPrefix { get; set; } = string.Empty; // e.g. "MPSSE_ADBUS4"
    public string RoleNote { get; set; } = string.Empty;
    public bool Enabled { get; set; }
    public string Port { get; set; } = "GPIOB";
    public int Pin { get; set; }
    public bool OpenDrain { get; set; }
    public string InputMode { get; set; } = "GPIO_Mode_IPU";

    public string PinLabel => $"{Port.Replace("GPIO", "P")}{Pin}";
}

public sealed class BoardBuildConfig
{
    // LED & Bootloader button
    public bool LedEnable { get; set; } = true;
    public string LedPort { get; set; } = "GPIOC";
    public int LedPin { get; set; } = 8;
    public bool LedActiveHigh { get; set; } = true;

    public bool BootBtnEnable { get; set; } = false;
    public string BootBtnPort { get; set; } = "GPIOA";
    public int BootBtnPin { get; set; } = 8;

    // SWD on SPI2 (reserved / CMSIS-DAP v2)
    public bool SwdDualWire { get; set; } = false;
    public string SwdClkPort { get; set; } = "GPIOB";
    public int SwdClkPin { get; set; } = 13;
    public string SwdDioPort { get; set; } = "GPIOB";
    public int SwdDioPin { get; set; } = 15;
    public string SwdDioInPort { get; set; } = "GPIOB";
    public int SwdDioInPin { get; set; } = 14;
    public string SwdNrstPort { get; set; } = "GPIOB";
    public int SwdNrstPin { get; set; } = 12;

    // USB / CMSIS-DAP Strings
    public string UsbManufStr { get; set; } = "Xilinx";
    public string UsbProdStr { get; set; } = "XLink JTAG";
    public string UsbUartStr { get; set; } = "XLink UART";
    public string UsbDapStr { get; set; } = "XLink CMSIS-DAP v2";
    public string DapVendorStr { get; set; } = "XLink";
    public string UsbSnPrefix { get; set; } = "XL";

    // CMake build_options.cmake
    public string FtdiDev { get; set; } = "FT2232H";
    public string ExtraIntf { get; set; } = "WINUSB";
    public bool ForceUsbFs { get; set; } = false;
    public bool UseHwSpi { get; set; } = true;
    public string OcTestMhz { get; set; } = "0";
    public bool DebugPrint { get; set; } = false;
    public bool UidSerial { get; set; } = true;

    // 12-pin MPSSE GPIO (ADBUS4..7 + ACBUS0..7)
    public List<MpssePinConfig> MpssePins { get; set; } = CreateDefaultMpssePins();

    public static List<MpssePinConfig> CreateDefaultMpssePins() =>
    [
        new() { SignalName = "ADBUS4", MacroPrefix = "MPSSE_ADBUS4", RoleNote = "目标板 nRST (推荐开漏)", Enabled = false, Port = "GPIOB", Pin = 0, OpenDrain = true, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ADBUS5", MacroPrefix = "MPSSE_ADBUS5", RoleNote = "通用 IO (0x80/0x81 bit5)", Enabled = false, Port = "GPIOB", Pin = 5, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ADBUS6", MacroPrefix = "MPSSE_ADBUS6", RoleNote = "通用 IO (0x80/0x81 bit6)", Enabled = false, Port = "GPIOB", Pin = 8, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ADBUS7", MacroPrefix = "MPSSE_ADBUS7", RoleNote = "目标板 VREF_DET (推荐下拉)", Enabled = false, Port = "GPIOB", Pin = 1, OpenDrain = false, InputMode = "GPIO_Mode_IPD" },
        new() { SignalName = "ACBUS0", MacroPrefix = "MPSSE_ACBUS0", RoleNote = "高字节 IO (0x82/0x83 bit0)", Enabled = false, Port = "GPIOC", Pin = 0, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ACBUS1", MacroPrefix = "MPSSE_ACBUS1", RoleNote = "高字节 IO (0x82/0x83 bit1)", Enabled = false, Port = "GPIOC", Pin = 1, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ACBUS2", MacroPrefix = "MPSSE_ACBUS2", RoleNote = "高字节 IO (0x82/0x83 bit2)", Enabled = false, Port = "GPIOC", Pin = 2, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ACBUS3", MacroPrefix = "MPSSE_ACBUS3", RoleNote = "高字节 IO (0x82/0x83 bit3)", Enabled = false, Port = "GPIOC", Pin = 3, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ACBUS4", MacroPrefix = "MPSSE_ACBUS4", RoleNote = "高字节 IO (0x82/0x83 bit4)", Enabled = false, Port = "GPIOC", Pin = 4, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ACBUS5", MacroPrefix = "MPSSE_ACBUS5", RoleNote = "高字节 IO (0x82/0x83 bit5)", Enabled = false, Port = "GPIOC", Pin = 5, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ACBUS6", MacroPrefix = "MPSSE_ACBUS6", RoleNote = "高字节 IO (0x82/0x83 bit6)", Enabled = false, Port = "GPIOC", Pin = 6, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
        new() { SignalName = "ACBUS7", MacroPrefix = "MPSSE_ACBUS7", RoleNote = "高字节 IO (0x82/0x83 bit7)", Enabled = false, Port = "GPIOC", Pin = 7, OpenDrain = false, InputMode = "GPIO_Mode_IPU" },
    ];
}

public static class CodeGenerator
{
    public static readonly string[] AvailablePorts = ["GPIOA", "GPIOB", "GPIOC", "GPIOD"];
    public static readonly int[] AvailablePins = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15];
    public static readonly string[] AvailableInputModes = ["GPIO_Mode_IPU", "GPIO_Mode_IPD", "GPIO_Mode_IN_FLOATING"];

    private static readonly Dictionary<string, string> FixedReservedPins = new(StringComparer.OrdinalIgnoreCase)
    {
        ["PA2"] = "USART2_TX (Channel B UART)",
        ["PA3"] = "USART2_RX (Channel B UART)",
        ["PA4"] = "JTAG_TMS (Channel A)",
        ["PA5"] = "JTAG_TCK / SPI1_SCK",
        ["PA6"] = "JTAG_TDO / SPI1_MISO",
        ["PA7"] = "JTAG_TDI / SPI1_MOSI",
        ["PA11"] = "USBFS_DM",
        ["PA12"] = "USBFS_DP",
        ["PA13"] = "MCU_SWDIO",
        ["PA14"] = "MCU_SWCLK",
        ["PB6"] = "USBHS_DM (CH32V305/307)",
        ["PB7"] = "USBHS_DP (CH32V305/307)",
    };

    public static List<string> ValidatePinConflicts(BoardBuildConfig cfg)
    {
        var warnings = new List<string>();
        var used = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);

        void Claim(string pinKey, string owner, bool checkFixed = true)
        {
            if (checkFixed && FixedReservedPins.TryGetValue(pinKey, out string? fixedOwner))
            {
                warnings.Add($"[冲突] {owner} 使用了固定功能引脚 {pinKey} ({fixedOwner})");
            }
            if (used.TryGetValue(pinKey, out string? prevOwner))
            {
                warnings.Add($"[冲突] {owner} 与 {prevOwner} 重复占用了 {pinKey}");
            }
            else
            {
                used[pinKey] = owner;
            }
        }

        if (cfg.LedEnable)
            Claim(FmtPin(cfg.LedPort, cfg.LedPin), "状态 LED");
        if (cfg.BootBtnEnable)
            Claim(FmtPin(cfg.BootBtnPort, cfg.BootBtnPin), "Bootloader 按键");

        // Reserve SWD-on-SPI2 pins as advisory warning if user enables an MPSSE pin on PB12..15
        var swdPins = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
        {
            [FmtPin(cfg.SwdClkPort, cfg.SwdClkPin)] = "SWD_SWCLK (SPI2_SCK 预留)",
            [FmtPin(cfg.SwdDioPort, cfg.SwdDioPin)] = "SWD_SWDIO (SPI2_MOSI 预留)",
            [FmtPin(cfg.SwdDioInPort, cfg.SwdDioInPin)] = "SWD_SWDIO_IN (SPI2_MISO 预留)",
            [FmtPin(cfg.SwdNrstPort, cfg.SwdNrstPin)] = "SWD_nRST (预留)",
        };

        foreach (var p in cfg.MpssePins.Where(x => x.Enabled))
        {
            string key = p.PinLabel;
            Claim(key, $"MPSSE {p.SignalName}");
            if (swdPins.TryGetValue(key, out string? swdRole))
            {
                warnings.Add($"[提示] MPSSE {p.SignalName} 使用了 {key}，与预留的 {swdRole} 重叠");
            }
        }

        if (cfg.DebugPrint)
        {
            if (used.TryGetValue("PB10", out string? pb10Owner))
                warnings.Add($"[冲突] {pb10Owner} 与已开启的 USART3 调试输出 (PB10) 冲突");
        }

        return warnings;
    }

    public static string GenerateBoardCfgHeader(BoardBuildConfig cfg)
    {
        var sb = new StringBuilder();
        var adbus4 = cfg.MpssePins.First(p => p.SignalName == "ADBUS4");
        var adbus7 = cfg.MpssePins.First(p => p.SignalName == "ADBUS7");

        sb.AppendLine("#ifndef _BOARD_CFG_H_");
        sb.AppendLine("#define _BOARD_CFG_H_");
        sb.AppendLine();
        sb.AppendLine("#include \"ch32v30x.h\"");
        sb.AppendLine();
        sb.AppendLine("/* ============================================================================");
        sb.AppendLine(" * 硬件引脚集中宏定义 (由 FTLinkStudio 自动生成，亦支持手动修改或 CMake -D 覆盖)");
        sb.AppendLine(" * ============================================================================ */");
        sb.AppendLine();
        sb.AppendLine($"/* 1. 状态指示 LED ({FmtPin(cfg.LedPort, cfg.LedPin)}, {(cfg.LedActiveHigh ? "高电平点亮" : "低电平点亮")}) */");
        sb.AppendLine("#ifndef LED_STATUS_ENABLE");
        sb.AppendLine($"#define LED_STATUS_ENABLE  {(cfg.LedEnable ? 1 : 0)}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine("#ifndef LED_GPIO_RCC");
        sb.AppendLine($"#define LED_GPIO_RCC       {PortToRcc(cfg.LedPort)}");
        sb.AppendLine($"#define LED_GPIO_PORT      {cfg.LedPort}");
        sb.AppendLine($"#define LED_GPIO_PIN       GPIO_Pin_{cfg.LedPin}");
        sb.AppendLine($"#define LED_ACTIVE_HIGH    {(cfg.LedActiveHigh ? 1 : 0)}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine($"/* 2. 可选 Bootloader 物理按键 ({FmtPin(cfg.BootBtnPort, cfg.BootBtnPin)}, 低电平触发) */");
        sb.AppendLine("#ifndef BOOTLOADER_BTN_ENABLE");
        sb.AppendLine($"#define BOOTLOADER_BTN_ENABLE {(cfg.BootBtnEnable ? 1 : 0)}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine("#ifndef BTN_GPIO_RCC");
        sb.AppendLine($"#define BTN_GPIO_RCC       {PortToRcc(cfg.BootBtnPort)}");
        sb.AppendLine($"#define BTN_GPIO_PORT      {cfg.BootBtnPort}");
        sb.AppendLine($"#define BTN_GPIO_PIN       GPIO_Pin_{cfg.BootBtnPin}");
        sb.AppendLine($"#define BTN_EXTI_PORT_SRC  GPIO_PortSource{cfg.BootBtnPort}");
        sb.AppendLine($"#define BTN_EXTI_PIN_SRC   GPIO_PinSource{cfg.BootBtnPin}");
        sb.AppendLine($"#define BTN_EXTI_LINE      EXTI_Line{cfg.BootBtnPin}");
        sb.AppendLine($"#define BTN_EXTI_IRQn      {PinToExtiIrq(cfg.BootBtnPin)}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine($"/* 3. 可选目标板硬件复位 nRST (映射至 MPSSE ADBUS4, {adbus4.PinLabel}) */");
        sb.AppendLine("#ifndef TARGET_NRST_ENABLE");
        sb.AppendLine($"#define TARGET_NRST_ENABLE {(adbus4.Enabled ? 1 : 0)}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine("#ifndef TARGET_NRST_GPIO_RCC");
        sb.AppendLine($"#define TARGET_NRST_GPIO_RCC   {PortToRcc(adbus4.Port)}");
        sb.AppendLine($"#define TARGET_NRST_GPIO_PORT  {adbus4.Port}");
        sb.AppendLine($"#define TARGET_NRST_GPIO_PIN   GPIO_Pin_{adbus4.Pin}");
        sb.AppendLine("#define TARGET_NRST_ADBUS_BIT  4U");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine($"/* 4. 可选目标板供电状态监测 VREF_DET (映射至 MPSSE ADBUS7, {adbus7.PinLabel}) */");
        sb.AppendLine("#ifndef TARGET_VREF_ENABLE");
        sb.AppendLine($"#define TARGET_VREF_ENABLE {(adbus7.Enabled ? 1 : 0)}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine("#ifndef TARGET_VREF_GPIO_RCC");
        sb.AppendLine($"#define TARGET_VREF_GPIO_RCC   {PortToRcc(adbus7.Port)}");
        sb.AppendLine($"#define TARGET_VREF_GPIO_PORT  {adbus7.Port}");
        sb.AppendLine($"#define TARGET_VREF_GPIO_PIN   GPIO_Pin_{adbus7.Pin}");
        sb.AppendLine("#define TARGET_VREF_ADBUS_BIT  7U");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine("/* 5. UID 派生唯一序列号开关 */");
        sb.AppendLine("#ifndef FTDI_UID_SERIAL");
        sb.AppendLine($"#define FTDI_UID_SERIAL {(cfg.UidSerial ? 1 : 0)}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine("/* ============================================================================");
        sb.AppendLine(" * 6. FT2232H Channel A 完整 12 路扩展 MPSSE GPIO (ADBUS4~7 + ACBUS0~7)");
        sb.AppendLine(" * ============================================================================ */");
        foreach (var p in cfg.MpssePins)
        {
            sb.AppendLine($"#ifndef {p.MacroPrefix}_ENABLE");
            if (p.SignalName == "ADBUS4")
            {
                sb.AppendLine($"#define {p.MacroPrefix}_ENABLE     TARGET_NRST_ENABLE");
                sb.AppendLine($"#define {p.MacroPrefix}_RCC        TARGET_NRST_GPIO_RCC");
                sb.AppendLine($"#define {p.MacroPrefix}_PORT       TARGET_NRST_GPIO_PORT");
                sb.AppendLine($"#define {p.MacroPrefix}_PIN        TARGET_NRST_GPIO_PIN");
            }
            else if (p.SignalName == "ADBUS7")
            {
                sb.AppendLine($"#define {p.MacroPrefix}_ENABLE     TARGET_VREF_ENABLE");
                sb.AppendLine($"#define {p.MacroPrefix}_RCC        TARGET_VREF_GPIO_RCC");
                sb.AppendLine($"#define {p.MacroPrefix}_PORT       TARGET_VREF_GPIO_PORT");
                sb.AppendLine($"#define {p.MacroPrefix}_PIN        TARGET_VREF_GPIO_PIN");
            }
            else
            {
                sb.AppendLine($"#define {p.MacroPrefix}_ENABLE     {(p.Enabled ? 1 : 0)}");
                sb.AppendLine($"#define {p.MacroPrefix}_RCC        {PortToRcc(p.Port)}");
                sb.AppendLine($"#define {p.MacroPrefix}_PORT       {p.Port}");
                sb.AppendLine($"#define {p.MacroPrefix}_PIN        GPIO_Pin_{p.Pin}");
            }
            sb.AppendLine($"#define {p.MacroPrefix}_OPEN_DRAIN {(p.OpenDrain ? 1 : 0)}");
            sb.AppendLine($"#define {p.MacroPrefix}_IN_MODE    {p.InputMode}");
            sb.AppendLine("#endif");
            sb.AppendLine();
        }

        sb.AppendLine("/* ============================================================================");
        sb.AppendLine(" * 7. CMSIS-DAP SWD 硬件 SPI2 加速预留引脚 (与 SPI1 JTAG / USART2 零冲突)");
        sb.AppendLine(" * ============================================================================ */");
        sb.AppendLine("#ifndef SWD_SPI_DUAL_WIRE");
        sb.AppendLine($"#define SWD_SPI_DUAL_WIRE      {(cfg.SwdDualWire ? 1 : 0)}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine("#ifndef SWD_SPI_PERIPH");
        sb.AppendLine("#define SWD_SPI_PERIPH         SPI2");
        sb.AppendLine("#define SWD_SPI_RCC            RCC_APB1Periph_SPI2");
        sb.AppendLine($"#define SWD_GPIO_RCC           {PortToRcc(cfg.SwdClkPort)}");
        sb.AppendLine($"#define SWD_CLK_PORT           {cfg.SwdClkPort}");
        sb.AppendLine($"#define SWD_CLK_PIN            GPIO_Pin_{cfg.SwdClkPin}");
        sb.AppendLine($"#define SWD_DIO_PORT           {cfg.SwdDioPort}");
        sb.AppendLine($"#define SWD_DIO_PIN            GPIO_Pin_{cfg.SwdDioPin}");
        sb.AppendLine($"#define SWD_DIO_IN_PORT        {cfg.SwdDioInPort}");
        sb.AppendLine($"#define SWD_DIO_IN_PIN         GPIO_Pin_{cfg.SwdDioInPin}");
        sb.AppendLine($"#define SWD_NRST_PORT          {cfg.SwdNrstPort}");
        sb.AppendLine($"#define SWD_NRST_PIN           GPIO_Pin_{cfg.SwdNrstPin}");
        sb.AppendLine("#endif");
        sb.AppendLine();
        sb.AppendLine("/* ============================================================================");
        sb.AppendLine(" * 8. XLink USB / CMSIS-DAP 字符串配置 (由 XLinkStudio 生成)");
        sb.AppendLine(" * ============================================================================ */");
        string Esc(string s) => (s ?? "").Replace("\\", "\\\\").Replace("\"", "\\\"");
        string snPref = (cfg.UsbSnPrefix ?? "XL").PadRight(2, 'X')[..2];
        sb.AppendLine($"#ifndef XLINK_USB_MANUF_STR\n#define XLINK_USB_MANUF_STR    \"{Esc(cfg.UsbManufStr)}\"\n#endif");
        sb.AppendLine($"#ifndef XLINK_USB_PROD_STR\n#define XLINK_USB_PROD_STR     \"{Esc(cfg.UsbProdStr)}\"\n#endif");
        sb.AppendLine($"#ifndef XLINK_USB_UART_STR\n#define XLINK_USB_UART_STR     \"{Esc(cfg.UsbUartStr)}\"\n#endif");
        sb.AppendLine($"#ifndef XLINK_USB_DAP_STR\n#define XLINK_USB_DAP_STR      \"{Esc(cfg.UsbDapStr)}\"\n#endif");
        sb.AppendLine($"#ifndef XLINK_DAP_VENDOR_STR\n#define XLINK_DAP_VENDOR_STR   \"{Esc(cfg.DapVendorStr)}\"\n#endif");
        sb.AppendLine($"#ifndef XLINK_DAP_PRODUCT_STR\n#define XLINK_DAP_PRODUCT_STR  \"{Esc(cfg.UsbDapStr)}\"\n#endif");
        sb.AppendLine($"#ifndef XLINK_USB_SN_PREFIX\n#define XLINK_USB_SN_PREFIX    \"{Esc(snPref)}\"\n#endif");
        sb.AppendLine();
        sb.AppendLine("/* ============================================================================");
        sb.AppendLine(" * Bootloader V2.x 共享元数据与防变砖备份寄存器协议");
        sb.AppendLine(" * ============================================================================ */");
        sb.AppendLine("#define BL_INFO_ADDR           0x08004FC0U");
        sb.AppendLine("#define BL_INFO_MAGIC          0x4654424CU /* \"FTBL\" */");
        sb.AppendLine();
        sb.AppendLine("#define BKP_MAGIC_ENTER_BL     0x5AA5U");
        sb.AppendLine("#define BKP_BOOT_CNT_BASE      0xB000U");
        sb.AppendLine("#define BKP_UPGRADE_DIRTY      0xD1A7U");
        sb.AppendLine("#define BKP_UPGRADE_TRIAL      0x7A1AU");
        sb.AppendLine();
        sb.AppendLine("typedef struct __attribute__((packed)) {");
        sb.AppendLine("    uint32_t magic;");
        sb.AppendLine("    uint8_t  ver_major;");
        sb.AppendLine("    uint8_t  ver_minor;");
        sb.AppendLine("    uint8_t  ver_patch;");
        sb.AppendLine("    uint8_t  flags;");
        sb.AppendLine("    uint32_t app_base;");
        sb.AppendLine("    uint32_t flash_end;");
        sb.AppendLine("    char     name[16];");
        sb.AppendLine("} bl_info_t;");
        sb.AppendLine();
        sb.AppendLine("#endif /* _BOARD_CFG_H_ */");
        return sb.ToString();
    }

    public static string GenerateBuildOptionsCmake(BoardBuildConfig cfg)
    {
        var adbus4 = cfg.MpssePins.First(p => p.SignalName == "ADBUS4");
        var adbus7 = cfg.MpssePins.First(p => p.SignalName == "ADBUS7");
        string OnOff(bool v) => v ? "ON" : "OFF";

        return $$"""
# ==============================================================================
# FTDI_Sim_Workspace 统一编译配置文件 (App/build_options.cmake)
# 由 XLinkStudio 生成，支持通过命令行 -D<选项>=<值> 覆盖
# ==============================================================================

set(FTDI_DEV "{{cfg.FtdiDev}}" CACHE STRING "Emulated FTDI device: FT2232H | FT232H")
set_property(CACHE FTDI_DEV PROPERTY STRINGS FT2232H FT232H)

option(FTDI_SWAP_PORT_AB "Swap FT2232H Port A (JTAG/MPSSE) and Port B (UART)" OFF)

set(BOARD_PROFILE "PMODMASTER" CACHE STRING "Target board profile: PMODMASTER | A7_CH32V305")
set_property(CACHE BOARD_PROFILE PROPERTY STRINGS PMODMASTER A7_CH32V305)

set(FTDI_EXTRA_INTF "{{cfg.ExtraIntf}}" CACHE STRING "Extra composite USB interface on MI_02: NONE | HID | WINUSB")
set_property(CACHE FTDI_EXTRA_INTF PROPERTY STRINGS NONE HID WINUSB)

option(FTDI_FORCE_USB_FS "Force USB Full-Speed (12 Mbps, 64B MPS) on USBHS PHY" {{OnOff(cfg.ForceUsbFs)}})
option(USE_HWSPI "Enable hardware SPI1+DMA JTAG acceleration" {{OnOff(cfg.UseHwSpi)}})
set(OC_TEST_MHZ "{{cfg.OcTestMhz}}" CACHE STRING "Optional MCU overclock frequency in MHz (0=144MHz default, 168, 192, 216)")
option(DEBUGPRINT_ENABLE "Enable USART3 debug printf output" {{OnOff(cfg.DebugPrint)}})
option(FTDI_UID_SERIAL "Derive unique USB & EEPROM Serial Number from CH32 96-bit UID" {{OnOff(cfg.UidSerial)}})
option(BOOTLOADER_BTN_ENABLE "Enable physical Bootloader trigger button" {{OnOff(cfg.BootBtnEnable)}})
option(TARGET_NRST_ENABLE "Enable target board hardware nRST output on ADBUS4" {{OnOff(adbus4.Enabled)}})
option(TARGET_VREF_ENABLE "Enable target board VREF presence sense on ADBUS7" {{OnOff(adbus7.Enabled)}})
option(LED_STATUS_ENABLE "Enable status indicator LED" {{OnOff(cfg.LedEnable)}})
option(SWD_SPI_DUAL_WIRE "Enable dual-wire SWD (PB15 MOSI + 470R + PB14 MISO)" {{OnOff(cfg.SwdDualWire)}})

if(FTDI_DEV STREQUAL "FT2232H")
    add_compile_definitions(FTDI_DEV=1)
elseif(FTDI_DEV STREQUAL "FT232H")
    add_compile_definitions(FTDI_DEV=0)
else()
    message(FATAL_ERROR "Invalid FTDI_DEV='${FTDI_DEV}'. Expected FT2232H or FT232H.")
endif()

if(FTDI_EXTRA_INTF STREQUAL "HID")
    add_compile_definitions(FTDI_EXTRA_INTF_HID=1)
elseif(FTDI_EXTRA_INTF STREQUAL "WINUSB")
    add_compile_definitions(FTDI_EXTRA_INTF_WINUSB=1)
elseif(NOT FTDI_EXTRA_INTF STREQUAL "NONE")
    message(FATAL_ERROR "Invalid FTDI_EXTRA_INTF='${FTDI_EXTRA_INTF}'. Expected NONE, HID, or WINUSB.")
endif()

if(FTDI_FORCE_USB_FS)
    add_compile_definitions(FTDI_FORCE_USB_FS=1)
endif()

if(USE_HWSPI)
    add_compile_definitions(USE_HWSPI=1)
else()
    add_compile_definitions(USE_HWSPI=0)
endif()

if(NOT OC_TEST_MHZ STREQUAL "0")
    add_compile_definitions(OC_TEST_MHZ=${OC_TEST_MHZ})
endif()

if(DEBUGPRINT_ENABLE)
    add_compile_definitions(DEBUGPRINT_ENABLE=1)
else()
    add_compile_definitions(DEBUGPRINT_ENABLE=0)
endif()

if(FTDI_UID_SERIAL)
    add_compile_definitions(FTDI_UID_SERIAL=1)
else()
    add_compile_definitions(FTDI_UID_SERIAL=0)
endif()

if(BOOTLOADER_BTN_ENABLE)
    add_compile_definitions(BOOTLOADER_BTN_ENABLE=1)
else()
    add_compile_definitions(BOOTLOADER_BTN_ENABLE=0)
endif()

if(TARGET_NRST_ENABLE)
    add_compile_definitions(TARGET_NRST_ENABLE=1)
else()
    add_compile_definitions(TARGET_NRST_ENABLE=0)
endif()

if(TARGET_VREF_ENABLE)
    add_compile_definitions(TARGET_VREF_ENABLE=1)
else()
    add_compile_definitions(TARGET_VREF_ENABLE=0)
endif()

if(LED_STATUS_ENABLE)
    add_compile_definitions(LED_STATUS_ENABLE=1)
else()
    add_compile_definitions(LED_STATUS_ENABLE=0)
endif()

if(SWD_SPI_DUAL_WIRE)
    add_compile_definitions(SWD_SPI_DUAL_WIRE=1)
else()
    add_compile_definitions(SWD_SPI_DUAL_WIRE=0)
endif()

if(FTDI_SWAP_PORT_AB)
    add_compile_definitions(FTDI_SWAP_PORT_AB=1)
else()
    add_compile_definitions(FTDI_SWAP_PORT_AB=0)
endif()

if(BOARD_PROFILE STREQUAL "PMODMASTER")
    add_compile_definitions(BOARD_PMODMASTER=1)
elseif(BOARD_PROFILE STREQUAL "A7_CH32V305")
    add_compile_definitions(BOARD_A7_CH32V305=1)
else()
    message(FATAL_ERROR "Invalid BOARD_PROFILE='${BOARD_PROFILE}'. Expected PMODMASTER or A7_CH32V305.")
endif()

message(STATUS "XLink Build Config: BOARD=${BOARD_PROFILE}, FTDI_DEV=${FTDI_DEV}, SWAP_AB=${FTDI_SWAP_PORT_AB}, FTDI_EXTRA_INTF=${FTDI_EXTRA_INTF}, SWD_DUAL_WIRE=${SWD_SPI_DUAL_WIRE}, FTDI_FORCE_USB_FS=${FTDI_FORCE_USB_FS}, USE_HWSPI=${USE_HWSPI}, OC_TEST_MHZ=${OC_TEST_MHZ}, UID_SN=${FTDI_UID_SERIAL}, BTN=${BOOTLOADER_BTN_ENABLE}, NRST=${TARGET_NRST_ENABLE}, VREF=${TARGET_VREF_ENABLE}, DEBUG=${DEBUGPRINT_ENABLE}")
""";
    }

    private static string FmtPin(string port, int pin) => $"{port.Replace("GPIO", "P")}{pin}";
    private static string PortToRcc(string port) => $"RCC_APB2Periph_{port}";
    private static string PinToExtiIrq(int pin) => pin switch
    {
        0 => "EXTI0_IRQn",
        1 => "EXTI1_IRQn",
        2 => "EXTI2_IRQn",
        3 => "EXTI3_IRQn",
        4 => "EXTI4_IRQn",
        >= 5 and <= 9 => "EXTI9_5_IRQn",
        _ => "EXTI15_10_IRQn",
    };
}
