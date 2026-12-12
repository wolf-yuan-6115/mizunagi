#include "controls.hpp"

#include <algorithm>

namespace mizunagi {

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
