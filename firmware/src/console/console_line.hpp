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

#include <array>
#include <string_view>

namespace mizunagi {

enum class Command {
    none, invalid, help, status, dac_info, dac_dump, dac_lock, power_status, usb_status,
    audio_stats, audio_timing, temperature, log_debug, log_info, reboot,
};

struct CommandInfo {
    const char* name;
    Command command;
    const char* summary;
};

inline constexpr auto console_commands = std::to_array<CommandInfo>({
    {"help", Command::help, "List commands"},
    {"status", Command::status, "Overall device state"},
    {"dac info", Command::dac_info, "DAC chip ID and status"},
    {"dac dump", Command::dac_dump, "DAC register values"},
    {"dac lock", Command::dac_lock, "DPLL lock and measured sample rate"},
    {"power status", Command::power_status, "Power phase and rail states"},
    {"usb status", Command::usb_status, "USB state and event counters"},
    {"audio stats", Command::audio_stats, "Buffer fill and error counts"},
    {"audio timing", Command::audio_timing, "Packet and interrupt timing"},
    {"temp", Command::temperature, "MCU temperature"},
    {"log level debug", Command::log_debug, "Show debug logs"},
    {"log level info", Command::log_info, "Hide debug logs"},
    {"reboot", Command::reboot, "Shut down audio and restart"},
});

class ConsoleLine {
public:
    Command add(char byte)
    {
        if (byte == '\r' || byte == '\n') {
            const auto command = malformed_ ? Command::invalid : parse({bytes_.data(), size_});
            size_ = 0;
            malformed_ = false;
            return command;
        }
        if (size_ == bytes_.size() || ((byte < ' ' || byte > '~') && byte != '\t')) {
            malformed_ = true;
        }
        if (!malformed_) {
            bytes_[size_++] = byte;
        }
        return Command::none;
    }

private:
    static Command parse(std::string_view line)
    {
        const auto start = line.find_first_not_of(" \t");
        if (start == std::string_view::npos) {
            return Command::none;
        }
        line = {line.data() + start, line.find_last_not_of(" \t") - start + 1};
        for (const auto& entry : console_commands) {
            if (line == entry.name) {
                return entry.command;
            }
        }
        return Command::invalid;
    }

    std::array<char, 64> bytes_{};
    std::size_t size_{};
    bool malformed_{};
};

} // namespace mizunagi
