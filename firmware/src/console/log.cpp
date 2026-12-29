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

#include "log.hpp"

#include "board/board.hpp"
#include "uart.hpp"

#include <algorithm>
#include <string_view>

#define NANOPRINTF_IMPLEMENTATION
#define NANOPRINTF_USE_FIELD_WIDTH_FORMAT_SPECIFIERS 1
#define NANOPRINTF_USE_PRECISION_FORMAT_SPECIFIERS 1
#define NANOPRINTF_USE_FLOAT_FORMAT_SPECIFIERS 0
#define NANOPRINTF_USE_LARGE_FORMAT_SPECIFIERS 1
#define NANOPRINTF_USE_SMALL_FORMAT_SPECIFIERS 1
#define NANOPRINTF_USE_BINARY_FORMAT_SPECIFIERS 0
#define NANOPRINTF_USE_WRITEBACK_FORMAT_SPECIFIERS 0
#define NANOPRINTF_USE_ALT_FORM_FLAG 1
#include "nanoprintf.h"

namespace mizunagi::logging {
namespace {

Level threshold = Level::info;
#if MIZUNAGI_USB_CDC
void (*mirror_sink)(std::span<const char>);
#endif
constexpr std::array level_names{"debug", "info", "warn", "error"};
constexpr std::size_t line_ending_size = 2;

void append_message(Line& line, const char* format, std::va_list args)
{
    const auto capacity = line.bytes.size() - line.size - line_ending_size;
    const auto count = npf_vsnprintf(line.bytes.data() + line.size, capacity + 1, format, args);
    line.size += std::min<std::size_t>(std::max(count, 0), capacity);
    line.bytes[line.size++] = '\r';
    line.bytes[line.size++] = '\n';
}

} // namespace

void set_level(Level level) { threshold = level; }

Line format_reply(const char* format, std::va_list args)
{
    constexpr std::string_view prefix = "> ";
    Line line{};
    std::ranges::copy(prefix, line.bytes.begin());
    line.size = prefix.size();
    append_message(line, format, args);
    return line;
}

#if MIZUNAGI_USB_CDC
void set_mirror(void (*sink)(std::span<const char>)) { mirror_sink = sink; }
#endif

void write(Level level, const char* subsystem, const char* message, ...)
{
    if (level < threshold) {
        return;
    }

    const auto uptime = Board::uptime_milliseconds();
    Line line{};
    const auto capacity = line.bytes.size() - line_ending_size;
    const auto count = npf_snprintf(line.bytes.data(), capacity + 1, "[%5llu.%03lu] %s: [%s] ",
                                    static_cast<unsigned long long>(uptime / 1000),
                                    static_cast<unsigned long>(uptime % 1000), subsystem,
                                    level_names[static_cast<unsigned>(level)]);
    line.size = std::min<std::size_t>(std::max(count, 0), capacity);
    std::va_list args;
    va_start(args, message);
    append_message(line, message, args);
    va_end(args);
    uart::log(line.text());
#if MIZUNAGI_USB_CDC
    if (mirror_sink) {
        mirror_sink(line.text());
    }
#endif
}

} // namespace mizunagi::logging
