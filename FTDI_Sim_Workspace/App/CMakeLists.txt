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

set(CMAKE_C_OUTPUT_EXTENSION .o)
set(CMAKE_CXX_OUTPUT_EXTENSION .o)

project("${PROJECT_NAME}" LANGUAGES C ASM CXX)

# ---------------------------------------------------------------------------
# User-configurable CMake build options
# ---------------------------------------------------------------------------
set(FTDI_EXTRA_INTF "NONE" CACHE STRING "Extra composite USB interface on MI_02: NONE | HID | WINUSB")
set_property(CACHE FTDI_EXTRA_INTF PROPERTY STRINGS NONE HID WINUSB)
option(FTDI_FORCE_USB_FS "Force USB Full-Speed (12 Mbps, 64B MPS) on USBHS PHY" OFF)
set(OC_TEST_MHZ "0" CACHE STRING "Optional MCU overclock frequency in MHz (0=default 144MHz, 168, 192, 216)")

# Use relative path
add_compile_options(-fmacro-prefix-map=${CMAKE_SOURCE_DIR}=..)

if(FTDI_FORCE_USB_FS)
    add_compile_definitions(FTDI_FORCE_USB_FS=1)
endif()

if(NOT OC_TEST_MHZ STREQUAL "0")
    add_compile_definitions(OC_TEST_MHZ=${OC_TEST_MHZ})
endif()

if(FTDI_EXTRA_INTF STREQUAL "HID")
    add_compile_definitions(FTDI_EXTRA_INTF_HID=1)
elseif(FTDI_EXTRA_INTF STREQUAL "WINUSB")
    add_compile_definitions(FTDI_EXTRA_INTF_WINUSB=1)
elseif(NOT FTDI_EXTRA_INTF STREQUAL "NONE")
    message(FATAL_ERROR "Invalid FTDI_EXTRA_INTF='${FTDI_EXTRA_INTF}'. Expected NONE, HID, or WINUSB.")
endif()

message(STATUS "FTDI_Sim Build Config: FTDI_EXTRA_INTF=${FTDI_EXTRA_INTF}, FTDI_FORCE_USB_FS=${FTDI_FORCE_USB_FS}, OC_TEST_MHZ=${OC_TEST_MHZ}")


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
endif()
set(CMAKE_C_FLAGS " -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8 -msave-restore -fmax-errors=20 -Os -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -fno-common -Wunused -Wuninitialized -g -I\"${CMAKE_CURRENT_SOURCE_DIR}/Debug\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/Core\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/User\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/Peripheral/inc\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/core\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/common\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/class/cdc\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/third_party/CherryUSB/class/hid\" -I\"${CMAKE_CURRENT_SOURCE_DIR}/User/usbd_ftdi\" -std=gnu11")
set(CMAKE_CXX_FLAGS " -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8 -msave-restore -fmax-errors=20 -Os -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -fno-common -Wunused -Wuninitialized -g -std=gnu++11 -fabi-version=0")
set(CMAKE_ASM_FLAGS " -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8 -msave-restore -fmax-errors=20 -Os -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -fno-common -Wunused -Wuninitialized -g -I\"${CMAKE_CURRENT_SOURCE_DIR}/Startup\" -x assembler-with-cpp -D__ASSEMBLY__ ")

add_executable("${TARGET_ARTIFACT}" ${SRC_FILES})

set_target_properties("${TARGET_ARTIFACT}" PROPERTIES LINK_FLAGS " -march=rv32imacxw -mabi=ilp32 -msmall-data-limit=8 -msave-restore -fmax-errors=20 -Os -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -fno-common -Wunused -Wuninitialized -g -T \"${CMAKE_CURRENT_SOURCE_DIR}/Ld/Link.ld\"   -nostartfiles -Xlinker --gc-sections -Wl,-Map,\"CH32V30x_JtagCable.map\" --specs=nano.specs --specs=nosys.specs -o \"CH32V30x_JtagCable.elf\" ")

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

