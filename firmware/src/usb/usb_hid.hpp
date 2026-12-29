/*
 * Mizunagi firmware and web app for the USB-C headphone DAC
 * Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include "core/reset.hpp"
#include "protocol.hpp"

#include <array>
#include <atomic>
#include <span>

namespace mizunagi::hid {

inline constexpr std::uint8_t in_endpoint = 0x86;
inline constexpr std::uint8_t interface_string = 5;
inline constexpr std::uint8_t command_report_id = 1;
inline constexpr std::uint8_t reset_bytes = 2;
inline constexpr unsigned descriptor_bytes = 25;

constexpr std::uint8_t interface_number(bool high_speed) { return (high_speed ? 2 : 1) + 2 * MIZUNAGI_USB_CDC; }
// 120 VU/LED reports and 60 two-part spectra share 500 high-speed polls per second.
constexpr std::uint8_t interval(bool high_speed) { return high_speed ? 5 : 8; } // 2 ms HS, 8 ms FS.

inline constexpr auto report_descriptor = std::to_array<std::uint8_t>({
    0x06, 0x31, 0xff, // Vendor usage page 0xff31
    0x09, 0x01,       // Mizunagi Controls
    0xa1, 0x01,       // Application collection
    0x15, 0x00, 0x26, 0xff, 0x00, // Byte value range
    0x75, 0x08, 0x95, 0x01,       // One byte per report, after its ID
    0x85, command_report_id, 0x09, 0x02, 0xb1, 0x02, // Command feature report
    0x95, 63,
    0x85, vu_report_id, 0x09, 0x03, 0x81, 0x02,
    0x85, spectrum_report_id, 0x09, 0x04, 0x81, 0x02,
    0x85, feature, 0x09, 0x05, 0xb1, 0x02,
    0xc0,
});

inline constexpr std::array<std::uint8_t, 9> class_descriptor{
    9, 0x21, 0x11, 0x01, 0, 1, 0x22, static_cast<std::uint8_t>(report_descriptor.size()), 0,
};

static_assert(report_descriptor.size() < 256);

enum class Request { invalid, set_feature, get_feature, set_command, get_command, get_input, set_idle, get_idle };

constexpr bool is_input_report(unsigned id) { return id == vu_report_id || id == spectrum_report_id; }

constexpr Request request(unsigned type, unsigned code, unsigned value, unsigned length)
{
    if (type == 0x21 && code == 0x09 && value == (0x0300 | command_report_id) && length == reset_bytes) {
        return Request::set_command;
    }
    if (value == (0x0300 | feature) && length == report_bytes) {
        if (type == 0x21 && code == 9) return Request::set_feature;
        if (type == 0xa1 && code == 1) return Request::get_feature;
    }
    if (type == 0xa1 && code == 0x01) {
        if (length == reset_bytes && value == (0x0300 | command_report_id)) {
            return Request::get_command;
        }
        if (length == report_bytes && (value >> 8) == 1 && is_input_report(value & 0xff)) {
            return Request::get_input;
        }
    }
    // Only indefinite idle is supported.
    if (type == 0x21 && code == 0x0a && (value == 0 || is_input_report(value)) && length == 0) {
        return Request::set_idle;
    }
    if (type == 0xa1 && code == 0x02 && is_input_report(value) && length == 1) {
        return Request::get_idle;
    }
    return Request::invalid;
}

class Commands {
public:
    bool accept(std::span<const std::uint8_t> report);
    bool request_reset(ResetTarget target);
    ResetTarget pending_reset() const { return pending_.load(std::memory_order_acquire); }

private:
    std::atomic<ResetTarget> pending_{ResetTarget::none};
};

} // namespace mizunagi::hid
