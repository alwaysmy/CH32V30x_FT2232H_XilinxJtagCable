# ============================================================================
# arm-none-eabi (GNU Arm Embedded) 通用工具链文件
#
# 用法:
#   cmake -G Ninja -B build -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake
#
# GD 官方 IDE（GD32 Embedded Builder / "GD ARM MCU" 工具链）内部使用的同样是
# arm-none-eabi-gcc（GNU Arm Embedded 工具链），并无 GigaDevice 自研编译器，
# 因此本工具链文件与官方工程产物等价；仅 GCC 版本可能不同。
#
# 指定工具链路径（二选一）:
#   cmake ... -DARM_GCC_BIN="C:/Program Files/Arm/GNU Toolchain .../bin"
#   或把 arm-none-eabi-gcc 所在目录加入 PATH 后直接 cmake
# ============================================================================

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

# 工具链 bin 目录提示（留空 = 从 PATH 查找）
set(ARM_GCC_BIN "" CACHE PATH "arm-none-eabi 工具链 bin 目录（可选）")

find_program(CMAKE_C_COMPILER   arm-none-eabi-gcc   HINTS "${ARM_GCC_BIN}" REQUIRED)
find_program(CMAKE_CXX_COMPILER arm-none-eabi-g++   HINTS "${ARM_GCC_BIN}" REQUIRED)
find_program(CMAKE_ASM_COMPILER arm-none-eabi-gcc   HINTS "${ARM_GCC_BIN}" REQUIRED)
find_program(CMAKE_AR           arm-none-eabi-ar    HINTS "${ARM_GCC_BIN}")
find_program(CMAKE_RANLIB       arm-none-eabi-ranlib HINTS "${ARM_GCC_BIN}")
find_program(CMAKE_OBJCOPY      arm-none-eabi-objcopy HINTS "${ARM_GCC_BIN}")
find_program(CMAKE_OBJDUMP      arm-none-eabi-objdump HINTS "${ARM_GCC_BIN}")
find_program(CMAKE_SIZE         arm-none-eabi-size  HINTS "${ARM_GCC_BIN}")
find_program(CMAKE_NM           arm-none-eabi-nm    HINTS "${ARM_GCC_BIN}")

# 让编译器探测阶段只做编译检查，不要求本工具链能链接宿主程序
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
