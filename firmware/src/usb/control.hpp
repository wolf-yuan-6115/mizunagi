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
#include "controls/controls.hpp"
#include "streams.hpp"

#include <optional>

namespace mizunagi {
class Board;
class Console;
class UsbAudio;
} // namespace mizunagi

namespace mizunagi::hid {

// Foreground owner of HID requests, deferred saves and live reports.
// USB interrupt handlers communicate through the mailbox and IN callbacks.
class Control {
public:
    Control(UsbAudio& usb, Board& board, Console& console)
        : usb_(usb), board_(board), console_(console) {}

    void initialize();
    void service(const LedFrame* refresh);

private:
    Status dispatch(const Work& work, Report& reply, Word now);
    Status begin_save(const Work& work, Report& reply, Word now);
    void service_save(Word now, bool cancel);
    void maintain_storage();
    void service_measurements(Word now, const LedFrame* refresh);
    void poll_input();

    UsbAudio& usb_;
    Board& board_;
    Console& console_;

    Word usb_generation_{};
    Word playback_session_{};
    Word pcm_rate_{};
    Streams streams_;
    Word deliveries_{};

    struct PendingSave {
        Work work;
        Word started;
        Byte startup_slot; // Zero saves the active profile.
    };
    std::optional<PendingSave> save_;
    eq::Journal journal_;
    eq::Journal::Write writer_{};
    bool maintenance_fault_{};
};

} // namespace mizunagi::hid
