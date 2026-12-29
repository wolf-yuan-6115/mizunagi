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

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace mizunagi::cdc {

inline constexpr std::uint8_t out_endpoint = 0x04;
inline constexpr std::uint8_t in_endpoint = 0x84;
inline constexpr std::uint8_t notification_endpoint = 0x85;
inline constexpr std::uint8_t interface_string = 4;
inline constexpr unsigned notification_packet = 16;
inline constexpr unsigned descriptor_bytes = 66;

constexpr std::uint8_t control_interface(bool high_speed) { return high_speed ? 2 : 1; }
constexpr std::uint8_t data_interface(bool high_speed) { return control_interface(high_speed) + 1; }
constexpr unsigned bulk_packet(bool high_speed) { return high_speed ? 512 : 64; }
constexpr unsigned notification_interval(bool high_speed) { return high_speed ? 7 : 8; }

enum class Request { invalid, set_line_coding, get_line_coding, set_control_line_state };

struct Control {
    std::array<std::uint8_t, 7> line_coding{0x00, 0xc2, 0x01, 0, 0, 0, 8}; // 115200 8N1
    bool dtr{};

    bool set_line_coding(std::span<const std::uint8_t> data)
    {
        if (data.size() != line_coding.size()) {
            return false;
        }
        std::ranges::copy(data, line_coding.begin());
        return true;
    }
};

constexpr Request request(bool high_speed, unsigned type, unsigned code, unsigned value,
                          unsigned index, unsigned length)
{
    if (index != control_interface(high_speed)) {
        return Request::invalid;
    }
    if (type == 0x21 && code == 0x20 && value == 0 && length == 7) {
        return Request::set_line_coding;
    }
    if (type == 0xa1 && code == 0x21 && value == 0 && length == 7) {
        return Request::get_line_coding;
    }
    if (type == 0x21 && code == 0x22 && value <= 3 && length == 0) {
        return Request::set_control_line_state;
    }
    return Request::invalid;
}

} // namespace mizunagi::cdc
