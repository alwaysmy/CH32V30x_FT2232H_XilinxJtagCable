# ==============================================================================
# FTDI_Sim_Workspace 统一编译配置文件 (App/build_options.cmake)
# ==============================================================================
# 说明：
#   1. 所有常用固件编译开关集中在此文件，修改默认值即可生效。
#   2. 任意选项均支持通过命令行 `cmake -S App -B App/build -D<选项>=<值>` 覆盖。
# ==============================================================================

# 1. 模拟的 FTDI 芯片型号：FT2232H (双通道 JTAG+UART, PID 0x6010) | FT232H (单通道 JTAG, PID 0x6014)
set(FTDI_DEV "FT2232H" CACHE STRING "Emulated FTDI device: FT2232H | FT232H")
set_property(CACHE FTDI_DEV PROPERTY STRINGS FT2232H FT232H)

# 2. FT2232H 附加第 3 个复合 USB 接口 (MI_02, EP5 0x85/0x05)：
#    NONE   - 标准双通道 FT2232H (SN: 2026040501)
#    HID    - 64B Vendor HID，CMSIS-DAP v1 就绪，Windows 免驱 (SN: 20260405H1)
#    WINUSB - Bulk + MS OS 2.0 BOS，CMSIS-DAP v2 GUID，Windows 免驱 (SN: 20260405W1)
set(FTDI_EXTRA_INTF "NONE" CACHE STRING "Extra composite USB interface on MI_02: NONE | HID | WINUSB")
set_property(CACHE FTDI_EXTRA_INTF PROPERTY STRINGS NONE HID WINUSB)

# 3. 强制 USBHS PHY 工作在 Full-Speed (12 Mbps, 64B MPS) 模式：OFF | ON
option(FTDI_FORCE_USB_FS "Force USB Full-Speed (12 Mbps, 64B MPS) on USBHS PHY" OFF)

# 4. 硬件 SPI1+DMA JTAG 加速开关：ON (启用，最高 36 MHz) | OFF (退回纯 GPIO Bit-Bang)
option(USE_HWSPI "Enable hardware SPI1+DMA JTAG acceleration" ON)

# 5. 可选 PLL2 超频测试主频 (MHz)：0 (默认 144 MHz 生产主频) | 168 | 192 | 216
set(OC_TEST_MHZ "0" CACHE STRING "Optional MCU overclock frequency in MHz (0=144MHz default, 168, 192, 216)")

# 6. USART3 (PB10) 调试日志输出开关：OFF (生产推荐) | ON
option(DEBUGPRINT_ENABLE "Enable USART3 debug printf output" OFF)

# 7. 基于 CH32 96-bit 硬件 UID 自动派生唯一 USB/EEPROM 序列号：ON (防止多设备冲突) | OFF
option(FTDI_UID_SERIAL "Derive unique USB & EEPROM Serial Number from CH32 96-bit UID" ON)

# 8. 物理 Bootloader 触发按键 (PA8 EXTI) 开关：OFF (默认关闭，推荐免拆机软触发) | ON
option(BOOTLOADER_BTN_ENABLE "Enable physical Bootloader trigger button (PA8)" OFF)

# 9. 目标板硬件复位 nRST 输出 (ADBUS4 / PB0) 开关：OFF | ON
option(TARGET_NRST_ENABLE "Enable target board hardware nRST output on ADBUS4" OFF)

# 10. 目标板供电状态监测 VREF_DET 输入 (ADBUS7 / PB1) 开关：OFF | ON
option(TARGET_VREF_ENABLE "Enable target board VREF presence sense on ADBUS7" OFF)

# ------------------------------------------------------------------------------
# 参数校验与宏注入
# ------------------------------------------------------------------------------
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

message(STATUS "FTDI_Sim Build Config: FTDI_DEV=${FTDI_DEV}, FTDI_EXTRA_INTF=${FTDI_EXTRA_INTF}, FTDI_FORCE_USB_FS=${FTDI_FORCE_USB_FS}, USE_HWSPI=${USE_HWSPI}, OC_TEST_MHZ=${OC_TEST_MHZ}, UID_SN=${FTDI_UID_SERIAL}, BTN=${BOOTLOADER_BTN_ENABLE}, NRST=${TARGET_NRST_ENABLE}, VREF=${TARGET_VREF_ENABLE}, DEBUG=${DEBUGPRINT_ENABLE}")
