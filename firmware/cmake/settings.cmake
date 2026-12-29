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

option(MIZUNAGI_RELEASE "Build an image intended for distribution" OFF)
option(MIZUNAGI_BOARD_QUALIFIED "Board passed the documented power and audio qualification" OFF)
option(MIZUNAGI_FLASH_QUAD "Use quad reads for the GD25Q16C boot flash" ON)
option(MIZUNAGI_ITCM "Run USB and audio interrupt paths from ITCM" ON)
option(MIZUNAGI_AMP_ENABLED "Enable headphone output during playback" ON)
set(MIZUNAGI_JACK_INSERTED "HIGH" CACHE STRING "Measured HP_DET level for insertion (LOW or HIGH)")
set(MIZUNAGI_USB_VID "" CACHE STRING "Authorized USB vendor ID in hexadecimal")
set(MIZUNAGI_USB_PID "" CACHE STRING "Authorized USB product ID in hexadecimal")
set(MIZUNAGI_USB_POWER_MA 500 CACHE STRING "Maximum configured input current in milliamps")
set(MIZUNAGI_RATE_MASK 0xff CACHE STRING "Rate mask, ordered from 44.1 to 384 kHz")
set(MIZUNAGI_MAX_VOLUME_CODE 0 CACHE STRING "Maximum DAC volume (minimum attenuation register code)")

if(MIZUNAGI_AMP_ENABLED AND NOT MIZUNAGI_JACK_INSERTED MATCHES "^(LOW|HIGH)$")
    message(FATAL_ERROR "Amp output requires the measured HP_DET level in MIZUNAGI_JACK_INSERTED.")
endif()
# Older bench caches used an empty value before the first jack measurement.
if(MIZUNAGI_JACK_INSERTED STREQUAL "HIGH" OR MIZUNAGI_JACK_INSERTED STREQUAL "")
    set(MIZUNAGI_JACK_ACTIVE_HIGH ON)
endif()
if(NOT MIZUNAGI_USB_POWER_MA MATCHES "^[1-9][0-9]*$" OR MIZUNAGI_USB_POWER_MA GREATER 500)
    message(FATAL_ERROR "MIZUNAGI_USB_POWER_MA must be between 1 and 500.")
endif()
if(NOT MIZUNAGI_MAX_VOLUME_CODE MATCHES "^(0|[1-9][0-9]*)$" OR MIZUNAGI_MAX_VOLUME_CODE GREATER 254)
    message(FATAL_ERROR "MIZUNAGI_MAX_VOLUME_CODE must be between 0 and 254.")
endif()
if(NOT MIZUNAGI_RATE_MASK MATCHES "^0x[0-9a-fA-F][0-9a-fA-F]?$")
    message(FATAL_ERROR "MIZUNAGI_RATE_MASK must be a nonzero hexadecimal byte.")
endif()
math(EXPR rate_mask "${MIZUNAGI_RATE_MASK}")
if(rate_mask EQUAL 0)
    message(FATAL_ERROR "MIZUNAGI_RATE_MASK must enable at least one rate.")
endif()

if(MIZUNAGI_USB_VID STREQUAL "" AND MIZUNAGI_USB_PID STREQUAL "" AND NOT MIZUNAGI_RELEASE)
    # pid.codes reserves this shared pair for private lab testing only.
    set(MIZUNAGI_USB_VID 0x1209)
    set(MIZUNAGI_USB_PID 0x0001)
endif()
foreach(id MIZUNAGI_USB_VID MIZUNAGI_USB_PID)
    if(NOT ${id} MATCHES "^0x[0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F]$")
        message(FATAL_ERROR "${id} must be a four-digit hexadecimal USB ID.")
    endif()
endforeach()
math(EXPR vid "${MIZUNAGI_USB_VID}")
math(EXPR pid "${MIZUNAGI_USB_PID}")
if(MIZUNAGI_RELEASE AND (NOT MIZUNAGI_BOARD_QUALIFIED OR NOT MIZUNAGI_AMP_ENABLED OR
                        NOT rate_mask EQUAL 255 OR (vid EQUAL 4617 AND pid LESS 17)))
    message(FATAL_ERROR "Distribution requires an authorized VID/PID, measured board settings and all eight rates qualified.")
endif()

configure_file(src/core/settings.hpp.in generated/settings.hpp @ONLY)
