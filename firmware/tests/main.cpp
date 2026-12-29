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

int main()
{
    mizunagi::tests::test_audio();
    mizunagi::tests::test_analysis();
    mizunagi::tests::test_journal();
    mizunagi::tests::test_equalizer();
    mizunagi::tests::test_controls();
    mizunagi::tests::test_leds();
    mizunagi::tests::test_usb();
    mizunagi::tests::test_streams();
    mizunagi::tests::test_playback();
}
