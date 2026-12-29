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

#include "equalizer.hpp"

namespace mizunagi::eq {
constexpr unsigned pages = 16;
using Page = std::array<Byte, 256>;
using Region = std::span<const Page, 2 * pages>;

class Journal {
public:
    using Write = bool (*)(unsigned page, const Page* data); // null erases one sector
    void load(Region region, Settings& settings);
    bool recovered() const { return recovered_; }
    bool blank() const { return blank_; }
    bool maintenance_needed() const { return migrating_ || free_[active_] <= 2; }
    bool full() const { return free_[active_] == 0 || migrating_; }
    hid::Status save(Region region, Write write, Settings& settings, Byte startup);
    // At most one verified page copy or one erase per idle call.
    hid::Status maintain(Region region, Write write);

private:
    void scan(Region region);
    bool append(Region region, Write write, Page& data);
    int latest_[profile_count + 1]{};
    Word serial_{};
    unsigned free_[2]{}, active_{};
    bool recovered_{}, blank_{}, migrating_{};
};
} // namespace mizunagi::eq
