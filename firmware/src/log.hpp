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
Line format(const char* prefix, const char* format, std::va_list args);
void initialize();
void set_level(Level level);
void write(Level level, const char* format, ...) __attribute__((format(printf, 2, 3)));
bool uart_idle();
#if MIZUNAGI_USB_CDC
void set_mirror(void (*sink)(std::span<const char>));
#endif

} // namespace mizunagi::logging
