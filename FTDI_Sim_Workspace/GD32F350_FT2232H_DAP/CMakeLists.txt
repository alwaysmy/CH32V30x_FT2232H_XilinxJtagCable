#############################################################[Chinese Manual]###################################################################
# *****工程路径不要包含中文字符和空格,否则可能会报错！*****
# 第一步： 确认机器上已经安装了MRS的工具链(假设当前平台为Linux,工具链路径为"/path/to/toolchain/RISC-V Embedded GCC12",工具链相关前缀为"riscv-wch-elf-")
# 第二步: 设置工具链路径,例如修改替换下方的set(TOOLCHAIN_FOLDER "/path/to/toolchain/RISC-V Embedded GCC12")
# 第三步: 设置工具链中相关可执行文件的前缀,例如修改替换下方的set(TOOLCHAIN_PREFIX "riscv-wch-elf-")
# 第四步: 执行 cd your/path/of/project
# 第五步: 执行 cmake -B build -G "Unix Makefiles"
# 第六步: 执行 cmake --build build
# 注意: 在Windows平台运行,需要a.安装GNU MAKE并将其路径(bin目录)添加到系统环境变量,之后执行cmake -B build -G "Unix Makefiles"(推荐)
#       或者b.安装MinGW,将其路径(bin目录)添加到系统环境变量,之后执行cmake -B build -G "MinGW Makefiles"
# 如有相关疑问,可通过support@mounriver.com联系我们
#################################################################################################################################################


#############################################################[English Manual]###################################################################
# Step 1: Confirm that the MRS toolchain has been installed on the machine. Assuming the current platform is Linux, 
#         the toolchain path is "/path/to/toolchain/RISC-V Embedded GCC12", and the toolchain-related prefix is "riscv-wch-elf-"
# Step 2: Set the toolchain path, for example, modify and replace the following "set (TOOLCHAIN_FOLDER "/path/to/toolchain/RISC-V Embedded GCC12")"
# Step 3: Set the prefix of the executable files in the toolchain,for example, modify and replace the following "set(TOOLCHAIN_PREFIX "riscv-wch-elf-")"
# Step 4: Call "cd your/path/of/project"
# Step 5: Call "cmake -B build -G "Unix Makefiles""
# Step 6: Call "cmake --build build"
# Note:   To run on Windows, you need: a. Install GNU MAKE and add its path (the bin directory) to the system environment PATH. 
#         Then call the execution of "cmake -B build -G "Unix Makefiles""(Recommanded).
#         or b. Install MinGW and add its path (the bin directory) to the system environment PATH. 
#         Then call the execution of "cmake -B build -G "MinGW Makefiles"".
# If you have any questions, please contact us at support@mounriver.com
#################################################################################################################################################


# Set CMake minimum require
cmake_minimum_required(VERSION 3.16)

# Set CMake sysytem name
set(CMAKE_SYSTEM_NAME Generic)

set(BOARD_PROFILE "GD32F350G8" CACHE STRING "Target board profile: GD32F350G8 | PMODMASTER | A7_CH32V305")

if(BOARD_PROFILE STREQUAL "GD32F350G8")
    if(NOT CMAKE_TOOLCHAIN_FILE)
        include("${CMAKE_CURRENT_SOURCE_DIR}/gd32_bsp/cmake/arm-none-eabi.cmake")
    endif()
    set(PROJECT_NAME "GD32F350_FT2232H_DAP")
    set(TARGET_ARTIFACT "GD32F350_FT2232H_DAP.elf")
else()
    # Skipping compiler detection and use custom toolchain
    SET(CMAKE_C_COMPILER_WORKS TRUE)
    SET(CMAKE_CXX_COMPILER_WORKS TRUE)
    SET(CMAKE_ASM_COMPILER_WORKS TRUE)

    # Use MRS3 GCC12 toolchain
    set(TOOLCHAIN_FOLDER "C:/MounRiver/MounRiver_Studio3/resources/app/resources/win32/components/WCH/Toolchain/RISC-V Embedded GCC12")
    set(TOOLCHAIN_PREFIX "riscv-wch-elf-")
    set(CMAKE_C_COMPILER "${TOOLCHAIN_FOLDER}/bin/${TOOLCHAIN_PREFIX}gcc.exe")
    set(CMAKE_CXX_COMPILER "${TOOLCHAIN_FOLDER}/bin/${TOOLCHAIN_PREFIX}g++.exe")
    set(CMAKE_ASM_COMPILER "${TOOLCHAIN_FOLDER}/bin/${TOOLCHAIN_PREFIX}gcc.exe")
    set(CMAKE_OBJCOPY "${TOOLCHAIN_FOLDER}/bin/${TOOLCHAIN_PREFIX}objcopy.exe")
    set(CMAKE_OBJDUMP "${TOOLCHAIN_FOLDER}/bin/${TOOLCHAIN_PREFIX}objdump.exe")
    set(CMAKE_SIZE "${TOOLCHAIN_FOLDER}/bin/${TOOLCHAIN_PREFIX}size.exe")
    set(CMAKE_AR "${TOOLCHAIN_FOLDER}/bin/${TOOLCHAIN_PREFIX}ar.exe")

    set(PROJECT_NAME "CH32V30x_JtagCable")
    set(TARGET_ARTIFACT "CH32V30x_JtagCable.elf")
endif()

set(CMAKE_C_OUTPUT_EXTENSION .o)
set(CMAKE_CXX_OUTPUT_EXTENSION .o)

project("${PROJECT_NAME}" LANGUAGES C ASM CXX)

# Load centralized user-configurable build options (all overridable via -D)
include("${CMAKE_CURRENT_SOURCE_DIR}/build_options.cmake")

# Use relative path
add_compile_options(-fmacro-prefix-map=${CMAKE_SOURCE_DIR}=..)

if(BOARD_PROFILE STREQUAL "GD32F350G8")
    set(GD32_BSP "${CMAKE_CURRENT_SOURCE_DIR}/gd32_bsp")
    set(SRC_FILES
        "${GD32_BSP}/gcc_startup/startup_gd32f3x0.S"
        "${GD32_BSP}/firmware/cmsis/src/system_gd32f3x0.c"
        "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Source/gd32f3x0_rcu.c"
        "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Source/gd32f3x0_gpio.c"
        "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Source/gd32f3x0_misc.c"
        "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Source/gd32f3x0_spi.c"
        "${GD32_BSP}/dwc2/usb_dc_dwc2.c"
        "${GD32_BSP}/dwc2/usb_glue_gd.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/core/usbd_core.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/ftdi_eeprom.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/ftdi_mpsse.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/usbd_ftdi.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/User/gd32_platform.c"
    )
    if(FTDI_EXTRA_INTF STREQUAL "WINUSB")
        list(APPEND SRC_FILES
            "${CMAKE_CURRENT_SOURCE_DIR}/User/dap/dap_core.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/User/dap/dap_phy_gd32f350.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/User/dap/dap_transport_usb.c"
        )
    endif()

    add_executable("${TARGET_ARTIFACT}" ${SRC_FILES})

    target_include_directories("${TARGET_ARTIFACT}" PRIVATE
        "${GD32_BSP}"
        "${GD32_BSP}/dwc2"
        "${GD32_BSP}/firmware/cmsis/inc"
        "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/User"
        "${CMAKE_CURRENT_SOURCE_DIR}/User/dap"
        "${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/core"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/common"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/class/cdc"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/class/hid"
    )

    option(USE_BOOTLOADER "Build GD32F350 App @ 0x08005000 + 20KB WinUSB Bootloader + merged image" ON)

    set(GD32_CPU_FLAGS -mcpu=cortex-m4 -mthumb -mfloat-abi=soft)
    target_compile_options("${TARGET_ARTIFACT}" PRIVATE
        ${GD32_CPU_FLAGS}
        -Os
        -ffunction-sections
        -fdata-sections
        -fno-common
        $<$<COMPILE_LANGUAGE:C>:-std=gnu11 -Wall -Wextra -Wno-unused-parameter>
    )

    if(USE_BOOTLOADER)
        set(LINKER_SCRIPT "${GD32_BSP}/ldscripts/gd32f3x0_app.ld")
        target_compile_definitions("${TARGET_ARTIFACT}" PRIVATE
            APP_FLASH_BASE=0x08005000U
            VECT_TAB_OFFSET=0x5000U
        )
    else()
        set(LINKER_SCRIPT "${GD32_BSP}/ldscripts/gd32f3x0_flash.ld")
    endif()

    target_link_options("${TARGET_ARTIFACT}" PRIVATE
        ${GD32_CPU_FLAGS}
        -T "${LINKER_SCRIPT}"
        -Wl,--gc-sections
        -Wl,-Map=${PROJECT_NAME}.map
        --specs=nano.specs
        --specs=nosys.specs
    )

    add_custom_command(TARGET "${TARGET_ARTIFACT}" POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary "${TARGET_ARTIFACT}" "${PROJECT_NAME}.bin"
        COMMAND ${CMAKE_OBJCOPY} -O ihex   "${TARGET_ARTIFACT}" "${PROJECT_NAME}.hex"
        COMMAND ${CMAKE_SIZE} --format=berkeley "${TARGET_ARTIFACT}"
    )

    if(USE_BOOTLOADER)
        set(BL_TARGET "GD32F350_Bootloader.elf")
        set(BL_SRC_FILES
            "${GD32_BSP}/gcc_startup/startup_gd32f3x0.S"
            "${GD32_BSP}/firmware/cmsis/src/system_gd32f3x0.c"
            "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Source/gd32f3x0_rcu.c"
            "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Source/gd32f3x0_gpio.c"
            "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Source/gd32f3x0_misc.c"
            "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Source/gd32f3x0_fmc.c"
            "${GD32_BSP}/dwc2/usb_dc_dwc2.c"
            "${GD32_BSP}/dwc2/usb_glue_gd.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/core/usbd_core.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/bl_iap.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/bl_usb.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/bl_main.c"
        )
        add_executable("${BL_TARGET}" ${BL_SRC_FILES})
        target_compile_definitions("${BL_TARGET}" PRIVATE
            BOARD_GD32F350G8=1
            GD32F350
            USE_STDPERIPH_DRIVER
            VECT_TAB_OFFSET=0x00U
        )
        target_include_directories("${BL_TARGET}" PRIVATE
            "${GD32_BSP}"
            "${GD32_BSP}/dwc2"
            "${GD32_BSP}/firmware/cmsis/inc"
            "${GD32_BSP}/firmware/GD32F3x0_standard_peripheral/Include"
            "${CMAKE_CURRENT_SOURCE_DIR}/Bootloader"
            "${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/core"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/common"
        )
        target_compile_options("${BL_TARGET}" PRIVATE
            ${GD32_CPU_FLAGS}
            -Os
            -ffunction-sections
            -fdata-sections
            -fno-common
            $<$<COMPILE_LANGUAGE:C>:-std=gnu11 -Wall -Wextra -Wno-unused-parameter>
        )
        target_link_options("${BL_TARGET}" PRIVATE
            ${GD32_CPU_FLAGS}
            -T "${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/gd32_bl_flash.ld"
            -Wl,--gc-sections
            -Wl,-Map=GD32F350_Bootloader.map
            --specs=nano.specs
            --specs=nosys.specs
        )
        add_custom_command(TARGET "${BL_TARGET}" POST_BUILD
            COMMAND ${CMAKE_OBJCOPY} -O binary --gap-fill 0xFF "${BL_TARGET}" "GD32F350_Bootloader.bin"
            COMMAND ${CMAKE_OBJCOPY} -O ihex   "${BL_TARGET}" "GD32F350_Bootloader.hex"
            COMMAND ${CMAKE_SIZE} --format=berkeley "${BL_TARGET}"
        )

        add_custom_target(GD32F350_Merged ALL
            DEPENDS "${BL_TARGET}" "${TARGET_ARTIFACT}"
            COMMAND python "${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/merge_firmware.py"
                "${CMAKE_CURRENT_BINARY_DIR}/GD32F350_Bootloader.bin"
                "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.bin"
                "${CMAKE_CURRENT_BINARY_DIR}/GD32F350_XLink_Merged.bin"
                "${CMAKE_CURRENT_BINARY_DIR}/GD32F350_XLink_Merged.hex"
            COMMENT "Merging GD32F350 Bootloader + App into GD32F350_XLink_Merged.bin/.hex"
        )
    endif()
    return()
endif()


set(SRC_FILES 
"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/port/ch32/ch32hs/usb_dc_usbhs.c"
"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/core/usbd_core.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/cdc_uart.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/cherryusb_port.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/ftdi_eeprom.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/ftdi_mpsse.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/jtag_ll.S"
"${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi/usbd_ftdi.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/cherryrb/chry_ringbuffer.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/ch32v30x_it.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/flash.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/iap.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/led_status.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/main.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/system_ch32v30x.c"
"${CMAKE_CURRENT_SOURCE_DIR}/User/systick_drv.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Startup/startup_ch32v30x_D8C.S"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_adc.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_bkp.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_can.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_crc.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_dac.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_dbgmcu.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_dma.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_dvp.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_eth.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_exti.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_flash.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_fsmc.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_gpio.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_i2c.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_iwdg.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_misc.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_opa.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_pwr.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_rcc.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_rng.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_rtc.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_sdio.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_spi.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_tim.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_usart.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/src/ch32v30x_wwdg.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Debug/debug.c"
"${CMAKE_CURRENT_SOURCE_DIR}/Core/core_riscv.c"
)
if(FTDI_EXTRA_INTF STREQUAL "HID")
    list(APPEND SRC_FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/class/hid/usbd_hid.c")
elseif(FTDI_EXTRA_INTF STREQUAL "WINUSB")
    list(APPEND SRC_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/User/dap/dap_core.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/User/dap/dap_phy_ch32v30x.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/User/dap/dap_transport_usb.c"
    )
endif()
set(CMAKE_C_FLAGS " -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8 -msave-restore -fmax-errors=20 -Os -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -fno-common -Wunused -Wuninitialized -g -I\"${CMAKE_CURRENT_SOURCE_DIR}/Debug\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/Core\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/User\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/User/dap\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/inc\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/core\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/common\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/class/cdc\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/class/hid\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi\" -std=gnu11")
set(CMAKE_CXX_FLAGS " -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8 -msave-restore -fmax-errors=20 -Os -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -fno-common -Wunused -Wuninitialized -g -std=gnu++11 -fabi-version=0")
set(CMAKE_ASM_FLAGS " -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8 -msave-restore -fmax-errors=20 -Os -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -fno-common -Wunused -Wuninitialized -g -I\"${CMAKE_CURRENT_SOURCE_DIR}/Startup\" -x assembler-with-cpp -D__ASSEMBLY__ ")

add_executable("${TARGET_ARTIFACT}" ${SRC_FILES})

if(BOARD_PROFILE STREQUAL "PMODMASTER")
    set(LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/Ld/Link_V307_64K.ld")
else()
    set(LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/Ld/Link.ld")
endif()

set_target_properties("${TARGET_ARTIFACT}" PROPERTIES LINK_FLAGS " -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8 -msave-restore -fmax-errors=20 -Os -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -fno-common -Wunused -Wuninitialized -g -T \"${LINKER_SCRIPT}\"   -nostartfiles -Xlinker --gc-sections -Wl,-Map,\"CH32V30x_JtagCable.map\" --specs=nano.specs --specs=nosys.specs -o \"CH32V30x_JtagCable.elf\" ")

target_link_libraries(
"${TARGET_ARTIFACT}" 
m
)

add_custom_command(TARGET "${TARGET_ARTIFACT}" 
POST_BUILD 
COMMAND ${CMAKE_OBJCOPY} ARGS -O binary  "CH32V30x_JtagCable.elf" "CH32V30x_JtagCable.bin"
COMMAND ${CMAKE_OBJCOPY} ARGS -O ihex  "CH32V30x_JtagCable.elf" "CH32V30x_JtagCable.hex"
COMMAND ${CMAKE_OBJDUMP} ARGS  --all-headers --demangle --disassemble -M xw "CH32V30x_JtagCable.elf" > "CH32V30x_JtagCable.lst"
COMMAND ${CMAKE_SIZE} ARGS  --format=berkeley "CH32V30x_JtagCable.elf"
)

