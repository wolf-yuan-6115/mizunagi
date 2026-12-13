#pragma once

#include <cstdint>
#include <optional>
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

class JackDetect {
public:
    void edge(std::uint32_t now);
    bool confirmed(bool inserted, std::uint32_t now);

private:
    std::uint32_t changed_at_{};
    bool confirmed_{};
};

inline constexpr unsigned led_count = 10;
inline constexpr unsigned led_words = led_count * 24 * 5;

class LedFrames {
public:
    bool sending() const { return pending_.has_value(); }
    bool ready(std::uint32_t now, std::uint8_t lit);
    void start(std::uint32_t now, std::uint8_t lit);
    bool timed_out(std::uint32_t now) const;
    void finish(std::uint32_t idle_at, bool success);

private:
    std::optional<std::uint32_t> latch_until_;
    std::optional<std::uint32_t> next_update_;
    std::optional<std::uint8_t> pending_;
    std::optional<std::uint8_t> shown_;
    std::uint32_t deadline_{};
};

// One DMA word per 250 ns tick. The pin is high before and after the frame.
void encode_led_frame(std::span<std::uint32_t, led_words> waveform, unsigned lit, std::uint32_t pin);

} // namespace mizunagi
