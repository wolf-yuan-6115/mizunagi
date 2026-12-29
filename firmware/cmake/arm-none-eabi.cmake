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

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR cortex-m7)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(DEFINED ENV{ARM_GNU_ROOT})
    set(arm_prefix "$ENV{ARM_GNU_ROOT}/bin/arm-none-eabi-")
else()
    set(arm_prefix arm-none-eabi-)
endif()

set(CMAKE_C_COMPILER "${arm_prefix}gcc")
set(CMAKE_CXX_COMPILER "${arm_prefix}g++")
set(CMAKE_ASM_COMPILER "${arm_prefix}gcc")
set(CMAKE_OBJCOPY "${arm_prefix}objcopy")

set(cpu "-mcpu=cortex-m7 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=hard")
set(CMAKE_C_FLAGS_INIT "${cpu}")
set(CMAKE_CXX_FLAGS_INIT "${cpu}")
set(CMAKE_ASM_FLAGS_INIT "${cpu}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${cpu}")
