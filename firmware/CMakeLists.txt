# Mizunagi firmware and web app for the USB-C headphone DAC
# Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU Affero General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU Affero General Public License for more details.
#
# You should have received a copy of the GNU Affero General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

cmake_minimum_required(VERSION 3.25)
project(mizunagi LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(MIZUNAGI_USB_CDC "Expose the USB CDC-ACM diagnostic console" OFF)

set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/.deps/sdk/mcuxsdk" CACHE PATH "Pinned MCUXpresso SDK")
set(cmsis "${sdk}/arch/arm/CMSIS")
set(dsp "${cmsis}/DSP")
if(NOT EXISTS "${dsp}/Include/arm_const_structs.h")
    message(FATAL_ERROR "Run just bootstrap to fetch the pinned CMSIS-DSP sources.")
endif()

# Use the same scalar FFT implementation in host tests and on Cortex-M7.
# Section GC leaves just the 256-point tables in the final image.
add_library(spectrum_fft STATIC
    "${dsp}/Source/CommonTables/arm_common_tables.c"
    "${dsp}/Source/CommonTables/arm_const_structs.c"
    "${dsp}/Source/TransformFunctions/arm_bitreversal2.c"
    "${dsp}/Source/TransformFunctions/arm_cfft_f32.c"
    "${dsp}/Source/TransformFunctions/arm_cfft_radix8_f32.c"
)
target_include_directories(spectrum_fft SYSTEM PUBLIC "${dsp}/Include" "${cmsis}/Core/Include"
                                           PRIVATE "${dsp}/PrivateInclude")
target_compile_options(spectrum_fft PRIVATE -O3 -fno-strict-aliasing -ffunction-sections -fdata-sections)

if(NOT CMAKE_CROSSCOMPILING)
    # CMSIS-DSP's portable GCC headers omit Arm-only intrinsics in this mode.
    target_compile_definitions(spectrum_fft PUBLIC __GNUC_PYTHON__)
    enable_testing()
    add_executable(mizunagi_tests
        tests/main.cpp
        tests/audio_test.cpp
        tests/analysis_test.cpp
        tests/journal_test.cpp
        tests/equalizer_test.cpp
        tests/controls_test.cpp
        tests/leds_test.cpp
        tests/usb_test.cpp
        tests/streams_test.cpp
        tests/playback_test.cpp
        src/audio/audio.cpp
        src/audio/equalizer.cpp
        src/audio/journal.cpp
        src/audio/filter.cpp
        src/audio/analysis.cpp
        src/audio/capture.cpp
        src/controls/controls.cpp
        src/usb/capabilities.cpp
        src/usb/descriptors.cpp
        src/usb/usb_hid.cpp
        src/usb/protocol.cpp
        src/usb/streams.cpp
        src/audio/playback.cpp
    )
    target_link_libraries(mizunagi_tests PRIVATE spectrum_fft)
    target_include_directories(mizunagi_tests PRIVATE src)
    target_compile_definitions(mizunagi_tests PRIVATE MIZUNAGI_USB_CDC=$<BOOL:${MIZUNAGI_USB_CDC}>)
    target_compile_options(mizunagi_tests PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME core COMMAND mizunagi_tests)
    return()
endif()

set(rt "${sdk}/devices/RT/RT1010")
set(chip "${rt}/MIMXRT1011")
set(evk "${sdk}/examples/_boards/evkmimxrt1010")
set(drivers "${sdk}/drivers")
set(usb "${sdk}/middleware/usb")
set(nanoprintf "${CMAKE_CURRENT_SOURCE_DIR}/.deps/sdk/nanoprintf" CACHE PATH "Pinned nanoprintf checkout")
if(NOT EXISTS "${chip}/MIMXRT1011.h")
    message(FATAL_ERROR "Run just bootstrap to fetch the RT1010 SDK.")
endif()
if(NOT EXISTS "${nanoprintf}/nanoprintf.h")
    message(FATAL_ERROR "Run just bootstrap to fetch nanoprintf.")
endif()

include(cmake/settings.cmake)
set_source_files_properties(src/audio/filter.cpp src/audio/analysis.cpp src/audio/capture.cpp PROPERTIES COMPILE_OPTIONS "-O3")
set(chapter9 "${sdk}/examples/usb_examples/usb_device_audio_speaker_lite/bm")
set(osa "${sdk}/components/osa")

add_executable(mizunagi.elf
    src/core/main.cpp
    src/audio/audio.cpp
    src/audio/equalizer.cpp
    src/audio/journal.cpp
    src/audio/filter.cpp
    src/audio/analysis.cpp
    src/audio/capture.cpp
    src/board/board.cpp
    src/board/nor.cpp
    src/console/console.cpp
    src/controls/controls.cpp
    src/controls/led.cpp
    src/console/log.cpp
    src/console/uart.cpp
    src/usb/capabilities.cpp
    src/usb/descriptors.cpp
    src/usb/usb_audio.cpp
    src/usb/control.cpp
    src/usb/usb_hid.cpp
    src/usb/protocol.cpp
    src/usb/streams.cpp
    src/audio/playback.cpp
    src/core/startup.cpp
    src/core/flash_config.c
    "${chip}/gcc/startup_MIMXRT1011.S"
    "${chip}/system_MIMXRT1011.c"
    "${chip}/drivers/fsl_clock.c"
    "${evk}/common/clock/clock_config.c"
    "${drivers}/common/fsl_common.c"
    "${drivers}/common/fsl_common_arm.c"
    "${drivers}/edma/fsl_edma.c"
    "${drivers}/dmamux/fsl_dmamux.c"
    "${drivers}/lpi2c/fsl_lpi2c.c"
    "${drivers}/lpuart/fsl_lpuart.c"
    "${drivers}/pit/fsl_pit.c"
    "${drivers}/sai/fsl_sai.c"
    "${usb}/device/usb_device_dci.c"
    "${usb}/device/usb_device_ehci.c"
    "${usb}/phy/usb_phy.c"
    "${chapter9}/usb_device_ch9.c"
    "${osa}/fsl_os_abstraction_bm.c"
    "${sdk}/components/lists/fsl_component_generic_list.c"
    "${sdk}/devices/RT/RT1050/MIMXRT1052/xip/fsl_flexspi_nor_boot.c"
)
target_link_libraries(mizunagi.elf PRIVATE spectrum_fft)
if(MIZUNAGI_USB_CDC)
    target_sources(mizunagi.elf PRIVATE src/usb/usb_cdc.cpp)
endif()
target_include_directories(mizunagi.elf PRIVATE src src/usb "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_include_directories(mizunagi.elf SYSTEM PRIVATE
    "${chip}" "${chip}/drivers" "${rt}/periph"
    "${drivers}/common" "${sdk}/arch/arm/CMSIS/Core/Include"
    "${evk}/xip" "${evk}/common/clock"
    "${drivers}/edma" "${drivers}/dmamux" "${drivers}/lpi2c" "${drivers}/sai" "${drivers}/pit"
    "${drivers}/lpuart" "${drivers}/tempmon" "${nanoprintf}"
    "${chapter9}" "${usb}/include" "${usb}/device" "${usb}/phy" "${osa}" "${osa}/config"
    "${sdk}/components/lists"
)
target_compile_definitions(mizunagi.elf PRIVATE
    CPU_MIMXRT1011DAE5A I2C_RETRY_TIMES=20000U
    XIP_EXTERNAL_FLASH=1 XIP_BOOT_HEADER_ENABLE=1 BOARD_FLASH_SIZE=0x200000U
    MIZUNAGI_FLASH_QUAD=$<BOOL:${MIZUNAGI_FLASH_QUAD}>
    MIZUNAGI_USB_CDC=$<BOOL:${MIZUNAGI_USB_CDC}>
    __START=Mizunagi_Start __STARTUP_CLEAR_BSS=1
)
target_compile_options(mizunagi.elf PRIVATE
    -fstack-usage
    -ffunction-sections -fdata-sections
    $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-fno-exceptions;-fno-rtti;-fno-threadsafe-statics;-fno-use-cxa-atexit>
)
set(linker "${CMAKE_CURRENT_BINARY_DIR}/mizunagi.ld")
set(itcm_sections "")
if(MIZUNAGI_ITCM)
    set(itcm_script "${CMAKE_CURRENT_SOURCE_DIR}/cmake/itcm.ld")
    set(itcm_sections "INCLUDE \"${itcm_script}\"")
    target_compile_definitions(mizunagi.elf PRIVATE MIZUNAGI_ITCM=1 __STARTUP_INITIALIZE_RAMFUNCTION=1)
    # Only the forward copy loop advances the SDK's flash cursor past .data.
    target_compile_options(mizunagi.elf PRIVATE $<$<COMPILE_LANGUAGE:ASM>:-U__PERFORMANCE_IMPLEMENTATION>)
    set_property(TARGET mizunagi.elf APPEND PROPERTY LINK_DEPENDS "${itcm_script}")
endif()
configure_file(cmake/mizunagi.ld.in "${linker}" @ONLY)
set_property(TARGET mizunagi.elf APPEND PROPERTY LINK_DEPENDS "${linker}")
target_link_options(mizunagi.elf PRIVATE
    -Wl,--emit-relocs
    -nostartfiles --specs=nano.specs --specs=nosys.specs
    "-T${linker}" "-Wl,--gc-sections,-Map=${CMAKE_CURRENT_BINARY_DIR}/mizunagi.map"
)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(firmware_image "${CMAKE_CURRENT_BINARY_DIR}/mizunagi.bin")
add_custom_command(TARGET mizunagi.elf POST_BUILD
    BYPRODUCTS "${firmware_image}"
    COMMAND "${CMAKE_OBJCOPY}" -O binary --gap-fill=0xff
            "$<TARGET_FILE:mizunagi.elf>" "${firmware_image}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_image.py"
            "${firmware_image}"
    VERBATIM
)
add_custom_target(firmware_memory_usage ALL
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/report_memory.py"
            "${CMAKE_NM}" "$<TARGET_FILE:mizunagi.elf>" "${firmware_image}"
    DEPENDS mizunagi.elf "${firmware_image}"
    COMMENT "Reporting firmware memory usage"
    VERBATIM
)
if(MIZUNAGI_ITCM)
    set_property(TARGET mizunagi.elf APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_ram.py")
    add_custom_command(TARGET mizunagi.elf POST_BUILD
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_ram.py"
                "${CMAKE_READELF}" "$<TARGET_FILE:mizunagi.elf>"
        VERBATIM)
endif()
