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

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace mizunagi {

class DebouncedButton {
public:
    bool pressed(bool raw, std::uint32_t now, bool enabled = true);
    bool held() const { return stable_; }

private:
    std::uint32_t changed_at_{};
    bool sampled_{};
    bool stable_{};
};

enum class VolumePress { none, up, down, both };

class VolumeButtons {
public:
    VolumePress update(bool up, bool down, std::uint32_t now, bool enabled);

private:
    DebouncedButton up_, down_;
    std::optional<std::uint32_t> repeat_at_;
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
inline constexpr unsigned vu_sample_ms = 17;
inline constexpr unsigned led_refresh_ms = 2 * vu_sample_ms;

struct Rgb {
    std::uint8_t red{};
    std::uint8_t green{};
    std::uint8_t blue{};
    bool operator==(const Rgb&) const = default;
};

using LedFrame = std::array<Rgb, led_count>;

// 24 MHz timer cycles per DMA word, five words per bit.
enum class LedTiming : unsigned { normal = 6, vu = 7 };

enum class DisplayLink { off, idle, streaming };
enum class DisplayButton { none, volume, mode };

class LedDisplay {
public:
    explicit LedDisplay(std::uint8_t loudest) : loudest_(loudest) {}
    LedFrame update(std::uint32_t now, DisplayLink link, DisplayButton button, std::uint8_t attenuation,
                    bool muted, std::uint32_t peak, bool activity = false);
    LedTiming timing() const { return timing_; }

private:
    enum class Mode { volume, vu };
    LedFrame render(std::uint32_t now, DisplayLink link, DisplayButton button, unsigned percent,
                    bool adjusted, bool muted, std::uint32_t peak);

    const std::uint8_t loudest_;
    Mode mode_{Mode::vu};
    LedTiming timing_{LedTiming::normal};
    DisplayLink link_{DisplayLink::off};
    bool muted_{};
    bool volume_during_intro_{};
    std::optional<std::uint32_t> idle_blink_started_;
    std::optional<std::uint32_t> mute_blink_started_;
    std::optional<std::uint32_t> button_wake_at_;
    std::optional<std::uint32_t> boot_started_;
    std::optional<std::uint32_t> intro_started_;
    std::optional<std::uint32_t> volume_changed_at_;
    std::optional<std::uint8_t> attenuation_;
    std::uint32_t last_update_{};
    unsigned inactive_ms_{};
    unsigned overlay_progress_{};
    unsigned volume_fade_ms_{};
    LedFrame volume_from_{};
    LedFrame volume_target_{};
};

class LedFrames {
public:
    bool sending() const { return pending_.has_value(); }
    bool showing_black() const { return shown_ == LedFrame{}; }
    bool ready(std::uint32_t now, const LedFrame& frame, bool blackout = false);
    bool try_start(std::uint32_t now, const LedFrame& frame, LedTiming timing = LedTiming::normal,
                   bool audio_reload_near = false);
    bool timed_out(std::uint32_t now) const;
    void finish(std::uint32_t idle_at, bool success);

private:
    std::optional<std::uint32_t> latch_until_;
    std::optional<std::uint32_t> next_update_;
    std::optional<std::uint32_t> deferred_at_;
    std::optional<LedFrame> pending_;
    std::optional<LedFrame> shown_;
    std::uint32_t deadline_{};
    bool failed_blackout_{};
};

// One DMA word per timer tick. The pin is high before and after the frame.
void encode_led_frame(std::span<std::uint32_t, led_words> waveform, const LedFrame& frame, std::uint32_t pin);

} // namespace mizunagi
