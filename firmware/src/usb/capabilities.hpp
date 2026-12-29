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

#include "descriptors.hpp"

namespace mizunagi::hid {

// The host uses the built mask for discovery, and the available mask to
// distinguish temporary conditions such as closed playback or a pending save.
struct Capabilities {
    uac::Identity identity;
    Byte rate_mask;
    bool amp_enabled;
    bool qualified;
    bool supports_writes;

    struct Availability {
        bool high_speed;
        bool pcm_ready;
        bool can_save;
    };
    void encode(Report& out, Availability state) const;
};

} // namespace mizunagi::hid
