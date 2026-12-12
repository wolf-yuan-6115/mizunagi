cmake_minimum_required(VERSION 3.25)
project(mizunagi LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_CROSSCOMPILING)
    enable_testing()
    add_executable(mizunagi_tests tests/core.cpp src/audio.cpp src/playback.cpp)
    target_include_directories(mizunagi_tests PRIVATE src)
    target_compile_options(mizunagi_tests PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME core COMMAND mizunagi_tests)
    return()
endif()

set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/.deps/sdk/mcuxsdk" CACHE PATH "Pinned MCUXpresso SDK")
set(rt "${sdk}/devices/RT/RT1010")
set(chip "${rt}/MIMXRT1011")
set(evk "${sdk}/examples/_boards/evkmimxrt1010")
set(drivers "${sdk}/drivers")
set(usb "${sdk}/middleware/usb")
if(NOT EXISTS "${chip}/MIMXRT1011.h")
    message(FATAL_ERROR "Run just bootstrap to fetch the RT1010 SDK.")
endif()

add_executable(mizunagi.elf
    src/main.cpp
    src/audio.cpp
    src/board.cpp
    src/playback.cpp
    src/startup.cpp
    src/flash_config.c
    "${chip}/gcc/startup_MIMXRT1011.S"
    "${chip}/system_MIMXRT1011.c"
    "${chip}/drivers/fsl_clock.c"
    "${evk}/common/clock/clock_config.c"
    "${drivers}/common/fsl_common.c"
    "${drivers}/common/fsl_common_arm.c"
    "${drivers}/edma/fsl_edma.c"
    "${drivers}/dmamux/fsl_dmamux.c"
    "${drivers}/lpi2c/fsl_lpi2c.c"
    "${drivers}/sai/fsl_sai.c"
    "${sdk}/devices/RT/RT1050/MIMXRT1052/xip/fsl_flexspi_nor_boot.c"
)
target_include_directories(mizunagi.elf PRIVATE src)
target_include_directories(mizunagi.elf SYSTEM PRIVATE
    "${chip}" "${chip}/drivers" "${rt}/periph"
    "${drivers}/common" "${sdk}/arch/arm/CMSIS/Core/Include"
    "${evk}/xip" "${evk}/common/clock"
    "${drivers}/edma" "${drivers}/dmamux" "${drivers}/lpi2c" "${drivers}/sai"
)
target_compile_definitions(mizunagi.elf PRIVATE
    CPU_MIMXRT1011DAE5A I2C_RETRY_TIMES=20000U
    XIP_EXTERNAL_FLASH=1 XIP_BOOT_HEADER_ENABLE=1 BOARD_FLASH_SIZE=0x200000U
    __START=Mizunagi_Start __STARTUP_CLEAR_BSS=1
)
target_compile_options(mizunagi.elf PRIVATE
    -ffunction-sections -fdata-sections -Wall -Wextra
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti;-fno-threadsafe-statics;-fno-use-cxa-atexit>
)
set(linker "${CMAKE_CURRENT_SOURCE_DIR}/cmake/mizunagi.ld")
set_target_properties(mizunagi.elf PROPERTIES LINK_DEPENDS "${linker}")
target_link_options(mizunagi.elf PRIVATE
    -nostartfiles --specs=nano.specs --specs=nosys.specs
    "-T${linker}" "-Wl,--gc-sections,-Map=${CMAKE_CURRENT_BINARY_DIR}/mizunagi.map"
)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(TARGET mizunagi.elf POST_BUILD
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/mizunagi.bin"
    COMMAND "${CMAKE_OBJCOPY}" -O binary --gap-fill=0xff
            "$<TARGET_FILE:mizunagi.elf>" "${CMAKE_CURRENT_BINARY_DIR}/mizunagi.bin"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_image.py"
            "${CMAKE_CURRENT_BINARY_DIR}/mizunagi.bin"
    COMMAND "${CMAKE_SIZE}" "$<TARGET_FILE:mizunagi.elf>"
    VERBATIM
)
