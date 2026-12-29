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

#include "console_line.hpp"
#include "log.hpp"
#include "usb/usb_audio.hpp"

#include <optional>

namespace mizunagi {

class Console {
public:
    Console(Board& board, UsbAudio& usb, Playback& playback)
        : board_(board), usb_(usb), playback_(playback) {}
    void service(std::uint32_t now);
    hid::Status diagnostic(const hid::Work& work, hid::Report& reply, std::uint32_t now);
    void disconnect_hid();

private:
    struct Terminal {
        ConsoleLine input;
        logging::Line pending_reply{};
        std::size_t help_index{console_commands.size()};
    };

    void service_input(Terminal& terminal, std::uint32_t now, auto read);
    void respond(Terminal& terminal, const char* format, ...) __attribute__((format(printf, 3, 4)));
    void execute(Terminal& terminal, Command command, std::uint32_t now);
    hid::Status start_dac(Terminal* terminal, Command command, std::uint32_t now);
    void service_dac(std::uint32_t now);
    hid::Status start_temperature(Terminal* terminal, std::uint32_t now);
    void service_temperature(std::uint32_t now);
    void finish(hid::Status status, const char* format, auto... values);
    void cancel_operation();
    hid::Report hid_reply_{};
    std::uint32_t hid_ticket_{};
    std::array<std::uint8_t, 58> dump_{};
    std::uint32_t dump_generation_{};
    bool dump_valid_{};
    void begin_reset(ResetTarget target, std::uint32_t now);
    void service_reset(std::uint32_t now);

    Board& board_;
    UsbAudio& usb_;
    Playback& playback_;
    Terminal uart_;
#if MIZUNAGI_USB_CDC
    Terminal cdc_;
    std::uint32_t cdc_session_{};
    std::uint32_t reboot_cdc_session_{};
#endif
    Terminal* operation_port_{};
    Command operation_{};
    unsigned dac_index_{};
    std::uint32_t next_dac_read_{};
    std::uint32_t dac_session_{};
    std::uint32_t dac_stop_sequence_{};
    std::uint32_t dac_lock_sequence_{};
    std::uint32_t dpll_ratio_{};
    std::uint32_t temperature_calibration_{};
    std::uint32_t temperature_started_{};
    Terminal* reboot_port_{};
    ResetTarget reset_target_{ResetTarget::none};
    std::uint32_t reset_requested_at_{};
    std::optional<std::uint32_t> usb_detached_at_;
};

} // namespace mizunagi
