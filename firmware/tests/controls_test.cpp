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

#include "suites.hpp"

#include "controls/controls.hpp"

#include <cassert>

namespace mizunagi::tests {
namespace {

void button_test()
{
    DebouncedButton button;
    assert(!button.pressed(true, 0xfffffff0));
    assert(!button.pressed(false, 0xfffffff5));
    assert(!button.pressed(true, 0xfffffffa));
    assert(!button.pressed(true, 13));
    assert(button.pressed(true, 14));
    assert(!button.pressed(true, 100));
    assert(!button.pressed(false, 102));
    assert(!button.pressed(false, 122));
    assert(!button.pressed(true, 123));
    assert(button.pressed(true, 143));
    assert(!button.pressed(false, 150, false));
    assert(!button.pressed(true, 170, false));
    assert(!button.pressed(true, 190));
    assert(!button.pressed(true, 220));
    assert(!button.pressed(false, 221));
    assert(!button.pressed(false, 241));
    assert(!button.pressed(true, 242));
    assert(button.pressed(true, 262));
}

void volume_hold_test()
{
    using enum VolumePress;
    VolumeButtons buttons;
    const auto hold_up = [&](std::uint32_t now) { return buttons.update(true, false, now, true); };
    assert(hold_up(0xffffffec) == none);
    assert(hold_up(0) == up);
    assert(hold_up(399) == none);
    assert(hold_up(400) == up);
    assert(hold_up(499) == none);
    assert(hold_up(500) == up);
    assert(hold_up(900) == up);
    assert(hold_up(901) == none);
    assert(buttons.update(false, false, 1000, true) == none);
    assert(buttons.update(false, false, 1020, true) == none);
    assert(buttons.update(false, true, 1030, true) == none);
    assert(buttons.update(false, true, 1050, true) == down);
    assert(buttons.update(false, true, 1450, true) == down);
    assert(buttons.update(false, true, 1500, false) == none);
    assert(buttons.update(false, true, 2000, true) == none);
}

void simultaneous_volume_test()
{
    using enum VolumePress;
    VolumeButtons buttons;
    assert(buttons.update(true, false, 0, true) == none);
    assert(buttons.update(true, false, 20, true) == up);
    assert(buttons.update(true, true, 420, true) == none);
    assert(buttons.update(true, true, 440, true) == both);
    assert(buttons.update(true, true, 900, true) == none);
    assert(buttons.update(true, false, 910, true) == none);
    assert(buttons.update(true, false, 930, true) == none);
    assert(buttons.update(true, false, 1400, true) == none);
}

void jack_wrap_test()
{
    JackDetect jack;
    jack.edge(0xfffffff5u);
    assert(!jack.confirmed(true, 8));
    assert(jack.confirmed(true, 9));
    assert(jack.confirmed(true, 0x80000009u));
    assert(jack.confirmed(true, 8)); // After another wrap, insertion stays latched.
    jack.edge(10);
    assert(!jack.confirmed(false, 10));
    jack.edge(11);
    assert(!jack.confirmed(true, 30));
    assert(jack.confirmed(true, 31));
}

} // namespace

void test_controls()
{
    button_test();
    volume_hold_test();
    simultaneous_volume_test();
    jack_wrap_test();
}

} // namespace mizunagi::tests
