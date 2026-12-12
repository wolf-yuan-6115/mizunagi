#pragma once

#include <cstdint>
#include <span>

namespace mizunagi {

class DebouncedButton {
public:
    bool pressed(bool raw, std::uint32_t now);

private:
    std::uint32_t changed_at_{};
    bool sampled_{};
    bool stable_{};
};

inline constexpr unsigned led_count = 10;
inline constexpr unsigned led_words = led_count * 24 * 5;

// One DMA word per 250 ns tick. The pin is high before and after the frame.
void encode_led_frame(std::span<std::uint32_t, led_words> waveform, unsigned lit, std::uint32_t pin);

} // namespace mizunagi
