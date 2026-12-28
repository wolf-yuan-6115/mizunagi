#pragma once

#include <array>
#include <cinttypes>
#include <cstdarg>
#include <span>

namespace mizunagi::logging {

enum class Level { debug, info, warning, error };

// Shared by the console and the automatic pre-restart fault report.
inline constexpr char audio_timing_format[] =
    "OUT=%" PRIu32 "/%" PRIu32 " rx=%" PRIu32 " need=%" PRIu32 " missing=%" PRIu32
    " rearm=%" PRIu32 "cy refill=%" PRIu32 "cy";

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
