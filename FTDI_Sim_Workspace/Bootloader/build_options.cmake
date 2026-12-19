# ==============================================================================
# FTDI_Sim_Workspace Bootloader 统一编译配置 (Bootloader/build_options.cmake)
# ==============================================================================
# 所有选项均支持通过 `cmake -S Bootloader -B Bootloader/build -D<选项>=<值>` 覆盖。

# 1. 物理 Bootloader 按键开关 (默认 OFF，避免无按键硬件悬空误触发)
option(BOOTLOADER_BTN_ENABLE "Enable physical Bootloader entry button (PA8 active-low)" OFF)

# 2. Bootloader 串口调试日志开关 (默认 OFF)
option(BL_DEBUG_ENABLE "Enable Bootloader debug printf" OFF)

if(BOOTLOADER_BTN_ENABLE)
    add_compile_definitions(BOOTLOADER_BTN_ENABLE=1)
else()
    add_compile_definitions(BOOTLOADER_BTN_ENABLE=0)
endif()

if(BL_DEBUG_ENABLE)
    add_compile_definitions(DEBUGPRINT_ENABLE=1)
endif()

message(STATUS "FTDI_Sim Bootloader Config: BOOTLOADER_BTN_ENABLE=${BOOTLOADER_BTN_ENABLE}, BL_DEBUG_ENABLE=${BL_DEBUG_ENABLE}")
