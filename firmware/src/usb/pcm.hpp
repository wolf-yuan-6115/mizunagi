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

#include "audio/audio.hpp"

#include <bit>
#include <cstring>

namespace mizunagi::uac {

// Indexed by AudioStreaming alternate setting. Preserve alt 1 for existing hosts.
inline constexpr std::array<std::uint8_t, 4> subslot_bytes{0, 4, 3, 2};

constexpr std::uint8_t bit_depth(unsigned alt) { return 8 * subslot_bytes[alt]; }

constexpr unsigned endpoint_bytes(unsigned alt)
{
    return rates.back().packet_bytes(subslot_bytes[alt]);
}

// The USB interrupt owns this DTCM scratch space. Read the non-cacheable
// DMA buffer once in aligned words and keep expanded samples local for the
// PCM ring and peak meter. Native 32-bit packets need no conversion.
class PcmDecoder {
public:
    std::span<const std::byte> unpack(std::span<const std::uint8_t> packet, const Rate& rate, unsigned alt)
    {
        static_assert(std::endian::native == std::endian::little);
        if (!alt || alt >= subslot_bytes.size())
            return {};
        const unsigned width = subslot_bytes[alt];
        if (packet.size() > endpoint_bytes(alt) || packet.size() > rate.packet_bytes(width) ||
            packet.size() % (2 * width) != 0)
            return {};
        if (width == 4)
            return std::as_bytes(packet);

        auto* out = samples_.data();
        const auto* src = packet.data();
        if (width == 2) {
            for (unsigned i = 0; i < packet.size(); i += 4) {
                const auto pair = word(src + i);
                *out++ = pair << 16;
                *out++ = pair & 0xffff0000u;
            }
        } else {
            // Two packed stereo frames occupy exactly three USB words.
            unsigned remaining = packet.size();
            while (remaining >= 12) {
                const auto a = word(src), b = word(src + 4), c = word(src + 8);
                *out++ = a << 8;
                *out++ = ((a >> 24) | (b << 8)) << 8;
                *out++ = ((b >> 16) | (c << 16)) << 8;
                *out++ = c & 0xffffff00u;
                src += 12;
                remaining -= 12;
            }
            if (remaining) {
                // Odd frame count. Only six bytes remain.
                const auto a = word(src);
                std::uint16_t b;
                std::memcpy(&b, src + 4, sizeof(b));
                *out++ = a << 8;
                *out++ = ((a >> 24) | (std::uint32_t{b} << 8)) << 8;
            }
        }
        return std::as_bytes(std::span{samples_.data(), out});
    }

private:
    static std::uint32_t word(const std::uint8_t* src)
    {
        std::uint32_t value;
        std::memcpy(&value, src, sizeof(value));
        return value;
    }

    std::array<std::uint32_t, max_packet_bytes / 4> samples_;
};

} // namespace mizunagi::uac
