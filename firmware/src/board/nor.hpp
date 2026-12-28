#pragma once

#include "audio/journal.hpp"

namespace mizunagi::nor {

inline constexpr std::uint32_t settings_offset = 0x1fe000;

inline eq::Region records()
{
    return eq::Region{reinterpret_cast<const eq::Page*>(0x60000000 + settings_offset), 2 * eq::pages};
}

// XIP-only builds can still read the journal but cannot program it safely.
#ifdef MIZUNAGI_ITCM
inline constexpr bool supports_writes = true;
eq::Journal::Write initialize_writer();
#else
inline constexpr bool supports_writes = false;
inline constexpr eq::Journal::Write initialize_writer() { return nullptr; }
#endif

} // namespace mizunagi::nor
