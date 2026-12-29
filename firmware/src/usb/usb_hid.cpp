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

#include "usb_hid.hpp"

namespace mizunagi::hid {

bool Commands::accept(std::span<const std::uint8_t> report)
{
    if (report.size() != reset_bytes || report[0] != command_report_id) {
        return false;
    }

    ResetTarget target;
    switch (report[1]) {
    case 0x01: // Reboot into the Mizunagi application after audio shuts down.
        target = ResetTarget::application;
        break;
    case 0x02: // Enter the RT1011 ROM downloader for USB firmware flashing.
        target = ResetTarget::rom_downloader;
        break;
    default:
        return false;
    }
    return request_reset(target);
}

bool Commands::request_reset(ResetTarget target)
{
    auto expected = ResetTarget::none;
    return pending_.compare_exchange_strong(expected, target, std::memory_order_release, std::memory_order_relaxed);
}

} // namespace mizunagi::hid
