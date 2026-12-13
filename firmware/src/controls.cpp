#include "controls.hpp"

#include <algorithm>

namespace mizunagi {
namespace {

constexpr unsigned led_refresh_ms = 34;

bool reached(std::uint32_t now, std::uint32_t deadline)
{
    return static_cast<std::int32_t>(now - deadline) >= 0;
}

} // namespace

bool DebouncedButton::pressed(bool raw, std::uint32_t now)
{
    if (raw != sampled_) {
        sampled_ = raw;
        changed_at_ = now;
    }
    if (sampled_ != stable_ && now - changed_at_ >= 20) {
        stable_ = sampled_;
        return stable_;
    }
    return false;
}

void JackDetect::edge(std::uint32_t now)
{
    changed_at_ = now;
    confirmed_ = false;
}

bool JackDetect::confirmed(bool inserted, std::uint32_t now)
{
    if (!confirmed_ && inserted && now - changed_at_ >= 20) {
        confirmed_ = true;
    }
    return inserted && confirmed_;
}

bool LedFrames::ready(std::uint32_t now, std::uint8_t lit)
{
    if (latch_until_ && reached(now, *latch_until_)) {
        latch_until_.reset();
    }
    if (next_update_ && reached(now, *next_update_)) {
        next_update_.reset();
    }
    // Blackout can bypass the refresh interval after a successful frame.
    return !sending() && !latch_until_ && shown_ != lit && (!next_update_ || (lit == 0 && shown_));
}

void LedFrames::start(std::uint32_t now, std::uint8_t lit)
{
    pending_ = lit;
    deadline_ = now + 3;
    next_update_ = now + led_refresh_ms;
}

bool LedFrames::timed_out(std::uint32_t now) const
{
    return reached(now, deadline_);
}

void LedFrames::finish(std::uint32_t idle_at, bool success)
{
    // Two tick increments guarantee at least one full millisecond of idle time.
    latch_until_ = idle_at + 2;
    if (success) {
        shown_ = pending_;
    } else {
        shown_.reset();
        next_update_ = idle_at + led_refresh_ms;
    }
    pending_.reset();
}

void encode_led_frame(std::span<std::uint32_t, led_words> waveform, unsigned lit, std::uint32_t pin)
{
    std::ranges::fill(waveform, 0);
    for (unsigned led = 0; led < led_count; ++led) {
        for (unsigned bit = 0; bit < 24; ++bit) {
            // GRB, MSB first. The inversion makes each first toggle a rising LED input edge.
            const bool one = led < lit && (51 & (0x80 >> (bit % 8))) != 0;
            const auto slot = (led * 24 + bit) * 5;
            waveform[slot] = pin;
            waveform[slot + (one ? 3 : 1)] = pin;
        }
    }
}

} // namespace mizunagi
