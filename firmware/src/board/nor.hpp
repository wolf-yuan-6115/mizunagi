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

#include "audio/journal.hpp"

namespace mizunagi::nor {

inline constexpr std::uint32_t settings_offset = 0x1fe000;

inline eq::Region records()
{
    return eq::Region{reinterpret_cast<const eq::Page*>(0x60000000 + settings_offset), 2 * eq::pages};
}

// XIP-only builds can still read the journal but cannot program it safely.
#ifdef MIZUNAGI_ITCM
inline constexpr bool supports_writes = true;
eq::Journal::Write initialize_writer();
#else
inline constexpr bool supports_writes = false;
inline constexpr eq::Journal::Write initialize_writer() { return nullptr; }
#endif

} // namespace mizunagi::nor
