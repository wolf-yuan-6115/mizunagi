#pragma once

#include <array>
#include <cstdarg>
#include <span>

namespace mizunagi::logging {

enum class Level { debug, info, warning, error };

struct Line {
    std::array<char, 160> bytes;
    std::size_t size;

    std::span<const char> text() const { return {bytes.data(), size}; }
};

// Foreground only. Every formatted line ends with CRLF, including truncated lines.
void set_level(Level level);
void write(Level level, const char* subsystem, const char* format, ...) __attribute__((format(printf, 3, 4)));
Line format_reply(const char* format, std::va_list args);
#if MIZUNAGI_USB_CDC
void set_mirror(void (*sink)(std::span<const char>));
#endif

} // namespace mizunagi::logging
