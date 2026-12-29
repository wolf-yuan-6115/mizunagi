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

// The other OUT buffer is already armed. Expand backwards in the completed
// buffer so a 32-bit store never overwrites a sample we still need to read.
inline std::span<const std::byte> unpack_pcm(std::span<std::uint8_t, max_packet_bytes> buffer,
                                            unsigned length, const Rate& rate, unsigned alt)
{
    static_assert(std::endian::native == std::endian::little);
    if (!alt || alt >= subslot_bytes.size())
        return {};
    const unsigned width = subslot_bytes[alt];
    if (length > endpoint_bytes(alt) || length > rate.packet_bytes(width) || length % (2 * width) != 0)
        return {};
    if (width == 4)
        return std::as_bytes(buffer.first(length));

    const unsigned samples = length / width;
    for (unsigned i = samples; i != 0; --i) {
        const auto* src = buffer.data() + (i - 1) * width;
        // Left-align two's-complement PCM, zero-filling the low bits.
        std::uint32_t value = std::uint32_t{src[width - 1]} << 24 | std::uint32_t{src[width - 2]} << 16;
        if (width == 3)
            value |= std::uint32_t{src[0]} << 8;
        std::memcpy(buffer.data() + (i - 1) * 4, &value, sizeof(value));
    }
    return std::as_bytes(buffer.first(samples * 4));
}

} // namespace mizunagi::uac
