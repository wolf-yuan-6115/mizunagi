#pragma once

#include <cstdint>

namespace mizunagi {

enum class ResetTarget : std::uint8_t { none, application, rom_downloader };

[[noreturn]] void reset(ResetTarget target);

} // namespace mizunagi
