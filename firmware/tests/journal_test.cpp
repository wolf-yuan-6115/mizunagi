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

#include "audio/journal.hpp"
#include <cassert>

namespace mizunagi::tests {
namespace {
using namespace eq;
std::array<Page, 32> flash;
unsigned limit;
bool program(unsigned i, const Page* p)
{
    if (p) {
        for (unsigned n = 0; n < std::min(limit, 256u); ++n)
            flash[i][n] &= (*p)[n];
        return limit >= 256;
    }
    assert(i == 0 || i == 16);
    for (unsigned n = 0; n < std::min(limit, 4096u); ++n)
        flash[i + n / 256][n % 256] = 255;
    return limit >= 4096;
}
} // namespace
void test_journal()
{
    using namespace eq;
    for (auto& p : flash)
        p.fill(255);
    Journal j;
    Settings s;
    j.load(flash, s);
    assert(j.blank() && s.active == 1 && !s.dirty());
    limit = 4096;
    assert(j.save(flash, program, s, 2) == hid::ok && s.active == 1);
    for (unsigned i = 1; i <= 5; ++i) {
        s.active = i;
        s.working.gain = -int(i);
        assert(j.save(flash, program, s, 0) == hid::ok && !s.dirty());
    }
    auto before = flash;
    // Install a valid high generation, then cross UINT32_MAX on two saves.
    auto& page = flash[5];
    hid::write(&page[8], UINT32_MAX - 1);
    Word crc = UINT32_MAX;
    for (unsigned i = 0; i < 252; ++i) {
        crc ^= page[i];
        for (unsigned b = 0; b < 8; ++b)
            crc = crc & 1 ? (crc >> 1) ^ 0xedb88320 : crc >> 1;
    }
    hid::write(&page[252], ~crc);
    for (unsigned i = 0; i < 5; ++i)
        flash[i].fill(255);
    j.load(flash, s);
    s.active = 5;
    s.working.gain = -123;
    assert(j.save(flash, program, s, 0) == hid::ok);
    s.working.gain = -456;
    assert(j.save(flash, program, s, 0) == hid::ok);
    j.load(flash, s);
    assert(s.slots[4].gain == -456 && hid::read(&flash[1][8]) == 0);
    flash[1][17] ^= 1;
    j.load(flash, s);
    assert(j.recovered() && s.slots[4].gain == -123);
    for (limit = 0; limit < 256; ++limit) {
        flash = before;
        j.load(flash, s);
        s.working.gain = 77;
        assert(j.save(flash, program, s, 0) == hid::failed && s.dirty());
        j.load(flash, s);
        assert(s.active == 2 && s.working.gain == -2);
    }
    flash = before;
    limit = 4096;
    j.load(flash, s);
    for (int i = 1; i <= 10; ++i) {
        s.working.gain = -i * 100;
        assert(j.save(flash, program, s, 0) == hid::ok);
    }
    assert(j.full());
    s.working.gain = 20;
    assert(j.save(flash, program, s, 0) == hid::storage_busy && s.dirty());
    for (unsigned stage = 0; stage <= 6; ++stage) {
        before = flash;
        for (limit = 0; limit < (stage == 6 ? 4096u : 256u); limit += 17) {
            flash = before;
            j.load(flash, s);
            j.maintain(flash, program);
            j.load(flash, s);
            assert(s.startup == 2 && s.working.gain == -1000);
            for (unsigned i = 1; i <= 5; ++i)
                if (i != 2)
                    assert(s.slots[i - 1].gain == -int(i));
        }
        flash = before;
        limit = 4096;
        j.load(flash, s);
        assert(j.maintain(flash, program) == (stage == 6 ? hid::ok : hid::pending));
    }
    assert(!j.full());
    for (int i = 0; i < 100; ++i) {
        s.working.gain = -i;
        assert(j.save(flash, program, s, 0) == hid::ok);
        while (j.maintain(flash, program) == hid::pending) {
        }
        j.load(flash, s);
        assert(s.active == 2 && s.working.gain == -i);
    }
}
} // namespace mizunagi::tests
