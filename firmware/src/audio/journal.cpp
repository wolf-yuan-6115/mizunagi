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

#include "journal.hpp"

namespace mizunagi::eq {
namespace {
constexpr Word tag = 0x31515a4d;
Word crc(const Page& p)
{
    Word c = ~Word{};
    for (unsigned i = 0; i < 252; ++i) {
        c ^= p[i];
        for (unsigned b = 0; b < 8; ++b)
            c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
    }
    return ~c;
}
bool erased(const Page& p)
{
    return std::ranges::all_of(p, [](Byte b) { return b == 255; });
}
Profile decode(const Page& p)
{
    Profile profile;
    profile.manual = p[12];
    profile.gain = std::int16_t(hid::read(&p[13], 2));
    for (unsigned i = 0; i < band_count; ++i)
        profile.bands[i] = Band::decode(&p[15 + 8 * i]);
    return profile;
}
bool valid(const Page& p)
{
    if (hid::read(p.data()) != tag || hid::read(&p[252]) != crc(p) || p[5] < 1 || p[5] > profile_count)
        return false;
    if (p[4] == 0)
        return p[6] == 0;
    return p[4] == 1 && p[6] == 83 && decode(p).valid();
}
bool newer(Word a, Word b)
{
    return std::int32_t(a - b) > 0;
}
Word serial(const Page& p)
{
    return hid::read(&p[8]);
}
} // namespace

void Journal::scan(Region region)
{
    std::ranges::fill(latest_, -1);
    free_[0] = free_[1] = pages;
    blank_ = true;
    serial_ = 0;
    for (unsigned i = 0; i < region.size(); ++i) {
        const auto& p = region[i];
        if (erased(p))
            continue;
        --free_[i / pages];
        if (!valid(p)) {
            recovered_ = true;
            continue;
        }
        if (blank_ || newer(serial(p), serial_))
            serial_ = serial(p);
        blank_ = false;
        auto& idx = latest_[p[4] ? p[5] : 0];
        if (idx < 0 || newer(serial(p), serial(region[idx])))
            idx = i;
    }
    migrating_ = free_[0] != pages && free_[1] != pages;
    // When both sectors contain records (including after a torn copy or
    // erase), consolidate into the one with space for all missing keys.
    active_ = migrating_ ? free_[1] > free_[0] : free_[0] == pages && free_[1] != pages;
    if (migrating_) {
        for (const auto i : latest_) {
            if (i >= 0 && serial(region[i]) == serial_ && free_[i / pages] >= std::size(latest_))
                active_ = i / pages;
        }
    }
}

void Journal::load(Region region, Settings& s)
{
    scan(region);
    s = Settings{};
    if (latest_[0] >= 0)
        s.startup = region[latest_[0]][5];
    for (unsigned key = 1; key <= profile_count; ++key)
        if (latest_[key] >= 0)
            s.slots[key - 1] = decode(region[latest_[key]]);
    s.active = s.startup;
    s.working = s.slots[s.active - 1];
}

bool Journal::append(Region region, Write write, Page& p)
{
    hid::write(&p[8], serial_ + 1);
    hid::write(&p[252], crc(p));
    for (unsigned i = active_ * pages; i < (active_ + 1) * pages; ++i) {
        if (!erased(region[i]))
            continue;
        if (!write(i, &p) || region[i] != p) {
            scan(region);
            return false;
        }
        --free_[active_];
        latest_[p[4] ? p[5] : 0] = i;
        ++serial_;
        blank_ = false;
        return true;
    }
    return false;
}

hid::Status Journal::save(Region region, Write write, Settings& s, Byte startup)
{
    if (startup > profile_count || !s.working.valid())
        return hid::invalid;
    if (startup ? s.startup == startup : !s.dirty())
        return hid::ok;
    if (full())
        return hid::storage_busy;
    Page p{};
    hid::write(p.data(), tag);
    p[4] = !startup;
    p[5] = startup ? startup : s.active;
    if (!startup) {
        p[6] = 83;
        p[12] = s.working.manual;
        hid::write(&p[13], s.working.gain, 2);
        for (unsigned i = 0; i < band_count; ++i)
            s.working.bands[i].encode(&p[15 + 8 * i]);
    }
    if (!append(region, write, p))
        return hid::failed;
    if (startup)
        s.startup = startup;
    else
        s.slots[s.active - 1] = s.working;
    ++s.version;
    return hid::ok;
}

hid::Status Journal::maintain(Region region, Write write)
{
    if (!migrating_) {
        if (free_[active_] > 2)
            return hid::ok;
        active_ ^= 1;
        migrating_ = true;
    }
    const unsigned old = active_ ^ 1;
    for (int i : latest_) {
        if (i >= 0 && unsigned(i) / pages == old) {
            Page copy = region[i];
            return append(region, write, copy) ? hid::pending : hid::failed;
        }
    }
    // No sole surviving key is in the victim. Even a partial erase is safe.
    const bool success = write(old * pages, nullptr);
    scan(region);
    return success && free_[old] == pages ? hid::ok : hid::failed;
}
} // namespace mizunagi::eq
