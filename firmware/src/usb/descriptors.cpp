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

#include "descriptors.hpp"

#include <algorithm>
#include <ranges>

namespace mizunagi::uac {
namespace {

constexpr std::uint8_t low(unsigned value) { return value & 0xff; }
constexpr std::uint8_t high(unsigned value) { return (value >> 8) & 0xff; }

template <std::size_t Size>
constexpr auto string_descriptor(const char16_t (&text)[Size])
{
    std::array<std::uint8_t, 2 * Size> bytes{};
    bytes[0] = bytes.size();
    bytes[1] = 3;
    for (unsigned index = 0; index < Size - 1; ++index) {
        bytes[2 * index + 2] = low(text[index]);
        bytes[2 * index + 3] = high(text[index]);
    }
    return bytes;
}

constexpr auto english = string_descriptor(u"\u0409");
constexpr auto vendor = string_descriptor(u"Mizunagi");
constexpr auto product = string_descriptor(u"Mizunagi USB Audio");
constexpr auto high_speed_required = string_descriptor(u"High-speed USB required");
constexpr auto controls = string_descriptor(u"Mizunagi Controls");

constexpr std::array<std::uint8_t, stream_descriptor_bytes> stream_descriptor(std::uint8_t alt)
{
    const auto width = subslot_bytes[alt];
    const auto packet = endpoint_bytes(alt);
    return {
        9, 4, as_interface, alt, 2, 1, 2, 0x20, 0,
        16, 0x24, 1, 1, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
        6, 0x24, 2, 1, width, bit_depth(alt),
        7, 5, out_endpoint, 0x05, low(packet), high(packet), 1,
        8, 0x25, 1, 0, 0, 0, 0, 0,
        7, 5, feedback_endpoint, 0x11, 4, 0, 4,
    };
}

constexpr std::array<std::uint8_t, hid::descriptor_bytes> hid_descriptor(bool hs)
{
    std::array<std::uint8_t, hid::descriptor_bytes> descriptor{
        9, 4, hid::interface_number(hs), 0, 1, 3, 0, 0, hid::interface_string,
    };
    const auto endpoint = std::ranges::copy(hid::class_descriptor, descriptor.begin() + 9).out;
    std::ranges::copy(std::array<std::uint8_t, 7>{
        7, 5, hid::in_endpoint, 3, hid::report_bytes, 0, hid::interval(hs),
    }, endpoint);
    return descriptor;
}

#if MIZUNAGI_USB_CDC
constexpr auto console = string_descriptor(u"Mizunagi Diagnostics");

constexpr std::array<std::uint8_t, cdc::descriptor_bytes> cdc_descriptor(bool hs)
{
    const auto control = cdc::control_interface(hs);
    const auto data = cdc::data_interface(hs);
    const auto bulk = cdc::bulk_packet(hs);
    return {
        8, 11, control, 2, 2, 2, 0, cdc::interface_string,
        9, 4, control, 0, 1, 2, 2, 0, cdc::interface_string,
        5, 0x24, 0, 0x20, 0x01, // CDC header 1.20
        5, 0x24, 1, 0, data, // Call management
        4, 0x24, 2, 2, // Line coding, control-line state and serial-state notification
        5, 0x24, 6, control, data, // Union
        7, 5, cdc::notification_endpoint, 3, cdc::notification_packet, 0,
        static_cast<std::uint8_t>(cdc::notification_interval(hs)),
        9, 4, data, 0, 2, 0x0a, 0, 0, 0,
        7, 5, cdc::out_endpoint, 2, low(bulk), high(bulk), 0,
        7, 5, cdc::in_endpoint, 2, low(bulk), high(bulk), 0,
    };
}
#endif

} // namespace

Descriptors::Descriptors(Identity identity)
    : device{18, 1, 0x00, 0x02, 0xef, 0x02, 0x01, 64,
             low(identity.vid), high(identity.vid), low(identity.pid), high(identity.pid),
             0x00, 0x01, 1, 2, 0, 1},
      qualifier{10, 6, 0x00, 0x02, 0xef, 0x02, 0x01, 64, 1, 0},
      high_speed{
          9, 2, low(high_speed_bytes), high(high_speed_bytes), hid::interface_number(true) + 1,
          1, 0, 0x80, low((identity.max_power_ma + 1) / 2),
          8, 11, ac_interface, 2, 1, 0, 0x20, 0, // IAD
          9, 4, ac_interface, 0, 1, 1, 1, 0x20, 0,
          9, 0x24, 1, 0x00, 0x02, 4, 64, 0, 0, // AC header
          8, 0x24, 0x0a, clock_id, 3, 7, 0, 0,
          17, 0x24, 2, 1, 0x01, 0x01, 0, clock_id, 2, 3, 0, 0, 0, 0, 0, 0, 0,
          18, 0x24, 6, feature_id, 1, 0x0f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
          12, 0x24, 3, 3, 0x02, 0x03, 0, feature_id, clock_id, 0, 0, 0,
          7, 5, status_endpoint, 3, status_bytes, 0, 4,
          9, 4, as_interface, 0, 0, 1, 2, 0x20, 0,
      },
      full_speed{9, 2, low(full_speed_bytes), high(full_speed_bytes), hid::interface_number(false) + 1,
                 1, 0, 0x80, 50, 9, 4, 0, 0, 0, 0xff, 0, 0, 3}
{
    auto stream = high_speed.begin() + stream_offset;
    for (unsigned alt = 1; alt < subslot_bytes.size(); ++alt)
        stream = std::ranges::copy(stream_descriptor(alt), stream).out;
#if MIZUNAGI_USB_CDC
    std::ranges::copy(cdc_descriptor(true), high_speed.end() - hid::descriptor_bytes - cdc::descriptor_bytes);
    std::ranges::copy(cdc_descriptor(false), full_speed.end() - hid::descriptor_bytes - cdc::descriptor_bytes);
#endif
    std::ranges::copy(hid_descriptor(true), high_speed.end() - hid::descriptor_bytes);
    std::ranges::copy(hid_descriptor(false), full_speed.end() - hid::descriptor_bytes);
    other_high_speed = high_speed;
    other_full_speed = full_speed;
    other_high_speed[1] = 7;
    other_full_speed[1] = 7;
}

std::span<const std::uint8_t> Descriptors::configuration(bool high, bool other_speed) const
{
    if (other_speed) {
        if (high) {
            return other_full_speed;
        }
        return other_high_speed;
    }
    if (high) {
        return high_speed;
    }
    return full_speed;
}

std::span<const std::uint8_t> Descriptors::string(unsigned index, unsigned language)
{
    if (index == 0) {
        return english;
    }
    if (language == 0x0409) {
        switch (index) {
        case 1: return vendor;
        case 2: return product;
        case 3: return high_speed_required;
        case hid::interface_string: return controls;
#if MIZUNAGI_USB_CDC
        case cdc::interface_string: return console;
#endif
        }
    }
    return {};
}

void encode(std::span<std::uint8_t> data, std::uint32_t value)
{
    for (auto& byte : data) {
        byte = value & 0xff;
        value >>= 8;
    }
}

std::uint32_t decode(std::span<const std::uint8_t> data)
{
    std::uint32_t value = 0;
    for (const auto byte : data | std::views::reverse) {
        value = (value << 8) | byte;
    }
    return value;
}

std::size_t clock_range(std::uint8_t rate_mask, std::span<std::uint8_t, 98> buffer)
{
    unsigned count = 0;
    for (const auto& rate : rates) {
        if (rate_enabled(rate, rate_mask)) {
            auto range = buffer.subspan(2 + count * 12, 12);
            encode(range.first(4), rate.hz);
            encode(range.subspan(4, 4), rate.hz);
            encode(range.last(4), 0);
            ++count;
        }
    }
    encode(buffer.first(2), count);
    return 2 + count * 12;
}

} // namespace mizunagi::uac
