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

#include "controls.hpp"

#include <algorithm>

namespace mizunagi {
namespace {

constexpr std::uint8_t brightness = 51;
constexpr Rgb white{brightness, brightness, brightness};
constexpr Rgb green{0, brightness, 0};
constexpr Rgb red{brightness, 0, 0};
constexpr Rgb cyan{0, brightness, brightness};
constexpr unsigned volume_fade_ms = 130;
constexpr unsigned overlay_fade_ms = 100;
constexpr unsigned overlay_hold_ms = 1500;
constexpr unsigned boot_sweep_ms = 570;
constexpr unsigned boot_ms = boot_sweep_ms + volume_fade_ms;
constexpr unsigned intro_effect_ms = 800;
constexpr unsigned intro_fade_ms = 200;
constexpr unsigned idle_blink_ms = 120000;
constexpr unsigned blink_period_ms = 1500;
constexpr unsigned blink_fade_ms = 200;
constexpr unsigned blink_fade_out_ms = 600;
constexpr unsigned button_wake_ms = 5000;
constexpr unsigned volume_hold_ms = 400;
constexpr unsigned volume_repeat_ms = 100;
constexpr unsigned streaming_dim_ms = 180000;
constexpr unsigned idle_dim_ms = 60000;
constexpr unsigned dimmed_percent = 60;
constexpr unsigned percent_per_led = 100 / led_count;

// The Linux mixer displays the cube root of linear gain. Each DAC step is -0.5 dB,
// so the displayed fraction is 10^(-code / 120). Build the table at compile time.
constexpr auto volume_percent = [] {
    std::array<std::uint8_t, 256> levels{};
    constexpr double ratio = 0.9809947127268773; // 10^(-1/120)
    double percent = 100;
    for (auto& level : levels) {
        level = static_cast<std::uint8_t>(percent + 0.5);
        percent *= ratio;
    }
    return levels;
}();

bool reached(std::uint32_t now, std::uint32_t deadline)
{
    return static_cast<std::int32_t>(now - deadline) >= 0;
}

Rgb mix(Rgb from, Rgb to, unsigned elapsed, unsigned duration)
{
    const auto channel = [=](unsigned a, unsigned b) {
        return static_cast<std::uint8_t>((a * (duration - elapsed) + b * elapsed + duration / 2) / duration);
    };
    return {channel(from.red, to.red), channel(from.green, to.green), channel(from.blue, to.blue)};
}

LedFrame mix(const LedFrame& from, const LedFrame& to, unsigned elapsed, unsigned duration)
{
    LedFrame result;
    for (unsigned i = 0; i < led_count; ++i) {
        result[i] = mix(from[i], to[i], elapsed, duration);
    }
    return result;
}

LedFrame bar(unsigned percent, LedFrame frame)
{
    for (auto& pixel : frame) {
        const auto level = std::min(percent, percent_per_led);
        pixel = mix(Rgb{}, pixel, level, percent_per_led);
        percent -= level;
    }
    return frame;
}

LedFrame bar(unsigned percent, Rgb color)
{
    LedFrame frame;
    frame.fill(color);
    return bar(percent, frame);
}

LedFrame blink_bar(std::uint32_t elapsed, unsigned percent, Rgb color)
{
    constexpr unsigned fade_end = blink_fade_out_ms + blink_fade_ms;
    const unsigned phase = elapsed % blink_period_ms;
    if (phase >= fade_end) {
        return {};
    }
    const unsigned fade = std::min({phase, blink_fade_ms, fade_end - phase});
    return mix({}, bar(percent, color), fade, blink_fade_ms);
}

int meter_percent(std::uint32_t peak)
{
    // Round the cube root of a Q31 magnitude to the nearest percent. Compare
    // cubes at half-percent boundaries to avoid floating point on the MCU.
    constexpr auto thresholds = [] {
        std::array<std::uint32_t, 100> result{};
        constexpr std::uint64_t scale = 200 * 200 * 200;
        for (unsigned i = 0; i < result.size(); ++i) {
            const std::uint64_t boundary = 2 * i + 1;
            const auto scaled = (boundary * boundary * boundary) << 31;
            result[i] = (scaled + scale - 1) / scale;
        }
        return result;
    }();
    return std::ranges::upper_bound(thresholds, peak) - thresholds.begin();
}

LedFrame boot_sweep(unsigned elapsed)
{
    constexpr Rgb pink{brightness, 22, 32};
    constexpr Rgb mint{21, brightness, 34};
    constexpr Rgb sky_blue{22, 34, brightness};
    constexpr unsigned middle = led_count / 2;
    // Move the head from pixel 9 to just past pixel 0 so the tail can exit.
    constexpr int pixel_width = 100;
    constexpr int tail_width = 3 * pixel_width;
    const int head = 9 * pixel_width - static_cast<int>(elapsed * 12 * pixel_width / boot_sweep_ms);
    LedFrame frame;
    for (unsigned i = 0; i < led_count; ++i) {
        const int distance = static_cast<int>(i) * pixel_width - head;
        const int intensity = distance < 0 ? pixel_width + distance :
                             (tail_width - distance) / 3;
        const auto color = i < middle ? mix(sky_blue, mint, i, middle) :
            mix(mint, pink, i - middle, led_count - 1 - middle);
        frame[i] = mix(Rgb{}, color, std::clamp(intensity, 0, pixel_width), pixel_width);
    }
    return frame;
}

LedFrame volume_intro(unsigned elapsed)
{
    constexpr Rgb lavender{36, 21, brightness};
    constexpr unsigned peak_ms = 270;
    constexpr unsigned dip_ms = 470;
    constexpr unsigned peak = 50;
    constexpr unsigned dip = 20;
    constexpr unsigned end = 80;
    if (elapsed < peak_ms) {
        return bar(elapsed * peak / peak_ms, lavender);
    }
    if (elapsed < dip_ms) {
        return bar(peak - (elapsed - peak_ms) * (peak - dip) / (dip_ms - peak_ms), lavender);
    }
    return bar(dip + (elapsed - dip_ms) * (end - dip) / (intro_effect_ms - dip_ms), lavender);
}

LedFrame vu_intro(unsigned elapsed)
{
    constexpr unsigned pulse_ms = intro_effect_ms / 2;
    const unsigned pulse = elapsed % pulse_ms;
    LedFrame frame{};
    for (unsigned pair = 0; pair < led_count / 2; ++pair) {
        const unsigned starts = pair * 36;
        const auto attack = std::clamp(static_cast<int>(pulse) - static_cast<int>(starts), 0, 54);
        const auto release = std::min(pulse_ms - pulse, 150u);
        const auto color = mix(Rgb{}, cyan, std::min<unsigned>(attack * 150 / 54, release), 150);
        frame[4 - pair] = frame[5 + pair] = color;
    }
    return frame;
}

} // namespace

bool DebouncedButton::pressed(bool raw, std::uint32_t now, bool enabled)
{
    if (!enabled) {
        // A button held across USB resume must be released before it can act.
        sampled_ = stable_ = raw;
        changed_at_ = now;
        return false;
    }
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

VolumePress VolumeButtons::update(bool up, bool down, std::uint32_t now, bool enabled)
{
    const bool increase = up_.pressed(up, now, enabled);
    const bool decrease = down_.pressed(down, now, enabled);
    if (!enabled || up_.held() == down_.held()) {
        repeat_at_.reset();
        return increase || decrease ? VolumePress::both : VolumePress::none;
    }
    if (increase || decrease) {
        repeat_at_ = now + volume_hold_ms;
    } else {
        // Stop on the first release sample and never replay missed steps.
        if (up != up_.held() || down != down_.held() || !repeat_at_ || !reached(now, *repeat_at_)) {
            return VolumePress::none;
        }
        repeat_at_ = now + volume_repeat_ms;
    }
    return up_.held() ? VolumePress::up : VolumePress::down;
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

LedFrame LedDisplay::meter(std::uint32_t peak, unsigned elapsed)
{
    // Smooth the bar length, keeping the color boundaries fixed. Step once per
    // millisecond regardless of how often the foreground loop runs.
    constexpr int attack_ms = 20, release_ms = 40;
    constexpr int scale = 256;
    const int target = meter_percent(peak) * scale;
    int level = vu_level_q8_.value_or(target);
    if (elapsed >= 6 * release_ms) {
        level = target;
    }
    for (unsigned i = 0; i < elapsed && level != target; ++i) {
        // Round toward the target so even the last LED goes completely dark.
        if (target > level) {
            level += (target - level + attack_ms - 1) / attack_ms;
        } else {
            level -= (level - target + release_ms - 1) / release_ms;
        }
    }
    vu_level_q8_ = level;
    constexpr Rgb jade{0, 51, 22}, blue{0, 13, 51}, hot_pink{51, 0, 26};
    constexpr LedFrame aurora{jade, jade, jade, jade, jade, blue, blue, blue, hot_pink, hot_pink};
    return bar((level + scale / 2) / scale, aurora);
}

LedFrame LedDisplay::update(std::uint32_t now, DisplayLink link, DisplayButton button, std::uint8_t attenuation,
                            bool muted, std::uint32_t peak, bool activity)
{
    const bool adjusted = attenuation_ && *attenuation_ != attenuation;
    attenuation_ = attenuation;
    const unsigned dim_after = link == DisplayLink::idle ? idle_dim_ms : streaming_dim_ms;
    if (activity || link != link_ || button != DisplayButton::none || adjusted || muted != muted_) {
        inactive_ms_ = 0;
    } else {
        inactive_ms_ += std::min<unsigned>(now - last_update_, dim_after - inactive_ms_);
    }
    muted_ = muted;

    const unsigned percent = volume_percent[std::max(attenuation, loudest_)];
    const auto frame = render(now, link, button, percent, adjusted, muted, peak);
    return inactive_ms_ == dim_after ? mix({}, frame, dimmed_percent, 100) : frame;
}

LedFrame LedDisplay::render(std::uint32_t now, DisplayLink link, DisplayButton button, unsigned percent,
                            bool adjusted, bool muted, std::uint32_t peak)
{
    timing_ = LedTiming::normal;
    const unsigned elapsed = now - last_update_;
    last_update_ = now;

    const auto target = bar(percent, percent >= 70 ? red : green);
    volume_fade_ms_ += std::min(elapsed, volume_fade_ms - volume_fade_ms_);
    const auto volume = volume_fade_ms_ == volume_fade_ms ? volume_target_ :
        mix(volume_from_, volume_target_, volume_fade_ms_, volume_fade_ms);
    if (target != volume_target_) {
        volume_from_ = volume;
        volume_target_ = target;
        volume_fade_ms_ = 0;
    }

    const bool idle = link == DisplayLink::idle;
    const bool muted_stream = link == DisplayLink::streaming && muted;
    const bool link_changed = link != link_;
    if (link_changed) {
        if (link == DisplayLink::off) {
            boot_started_.reset();
        } else if (link_ == DisplayLink::off) {
            boot_started_ = now;
        }
        link_ = link;
        // Resuming into idle starts a fresh blink window, just like closing the sink.
        idle_blink_started_ = idle ? std::optional{now} : std::nullopt;
        button_wake_at_.reset();
    }
    if (idle_blink_started_ && now - *idle_blink_started_ >= idle_blink_ms) {
        idle_blink_started_.reset();
    }
    if (!muted_stream) {
        mute_blink_started_.reset();
    } else if (!mute_blink_started_) {
        mute_blink_started_ = now;
    }
    if (button_wake_at_ && now - *button_wake_at_ >= button_wake_ms) {
        button_wake_at_.reset();
    }
    if (idle && button != DisplayButton::none) {
        button_wake_at_ = now;
        boot_started_.reset();
    }
    const bool awake = link == DisplayLink::streaming || button_wake_at_.has_value();
    if (link_changed || !awake) {
        intro_started_.reset();
    }
    const bool change_mode = awake && button == DisplayButton::mode;
    if (change_mode) {
        boot_started_.reset();
        mode_ = mode_ == Mode::volume ? Mode::vu : Mode::volume;
        intro_started_ = now;
    }
    if (link_changed || !awake || change_mode || muted_stream) {
        volume_changed_at_.reset();
        volume_during_intro_ = false;
        overlay_progress_ = 0;
    }

    const auto blink_started = awake ? mute_blink_started_ : idle_blink_started_;
    const auto blink = blink_started ? blink_bar(now - *blink_started, percent, idle ? white : green) : LedFrame{};
    const bool live_vu = link == DisplayLink::streaming && !muted && mode_ == Mode::vu;
    if (!live_vu) {
        vu_level_q8_.reset();
    }
    const auto base = !awake || muted_stream ? blink : live_vu ? meter(peak, elapsed) : volume;
    if (boot_started_) {
        const unsigned age = now - *boot_started_;
        if (age < boot_ms) {
            return age < boot_sweep_ms ? boot_sweep(age) :
                mix({}, base, age - boot_sweep_ms, volume_fade_ms);
        }
        boot_started_.reset();
    }
    if (!awake) {
        return base;
    }

    const bool show_volume = live_vu && !link_changed && adjusted;
    if (intro_started_) {
        const unsigned age = now - *intro_started_;
        volume_during_intro_ |= show_volume;
        if (age < intro_effect_ms) {
            return mode_ == Mode::volume ? volume_intro(age) : vu_intro(age);
        }
        if (age < intro_effect_ms + intro_fade_ms) {
            const auto end = mode_ == Mode::volume ? volume_intro(intro_effect_ms) : LedFrame{};
            return mix(end, base, age - intro_effect_ms, intro_fade_ms);
        }
        intro_started_.reset();
    }
    if (!live_vu) {
        return base;
    }

    // Advance in the previous direction before handling new input, so a reversal is continuous.
    if (volume_changed_at_) {
        const unsigned previous_age = now - elapsed - *volume_changed_at_;
        const unsigned hold_remaining = overlay_hold_ms - previous_age;
        overlay_progress_ += std::min({elapsed, hold_remaining, 2 * overlay_fade_ms - overlay_progress_});
        if (elapsed >= hold_remaining) {
            volume_changed_at_.reset();
            overlay_progress_ -= std::min(elapsed - hold_remaining, overlay_progress_);
        }
    } else {
        overlay_progress_ -= std::min(elapsed, overlay_progress_);
    }
    if (show_volume || volume_during_intro_) {
        volume_changed_at_ = now;
        volume_during_intro_ = false;
    }
    if (overlay_progress_ == 0) {
        timing_ = LedTiming::vu;
        return base;
    }
    if (overlay_progress_ <= overlay_fade_ms) {
        return mix(base, {}, overlay_progress_, overlay_fade_ms);
    }
    return mix({}, volume, overlay_progress_ - overlay_fade_ms, overlay_fade_ms);
}

bool LedFrames::ready(std::uint32_t now, const LedFrame& frame, bool blackout)
{
    if (latch_until_ && reached(now, *latch_until_)) {
        latch_until_.reset();
    }
    if (next_update_ && reached(now, *next_update_)) {
        next_update_.reset();
    }
    return !sending() && !latch_until_ && shown_ != frame && (!next_update_ || (blackout && !failed_blackout_));
}

void LedFrames::start(std::uint32_t now, const LedFrame& frame)
{
    pending_ = frame;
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
        failed_blackout_ = false;
    } else {
        shown_.reset();
        failed_blackout_ = pending_ == LedFrame{};
        next_update_ = idle_at + led_refresh_ms;
    }
    pending_.reset();
}

void encode_led_frame(std::span<std::uint32_t, led_words> waveform, const LedFrame& frame, std::uint32_t pin)
{
    for (unsigned led = 0; led < led_count; ++led) {
        const auto& pixel = frame[led];
        const unsigned grb = (unsigned{pixel.green} << 16) | (unsigned{pixel.red} << 8) | pixel.blue;
        for (unsigned bit = 0; bit < 24; ++bit) {
            // GRB, MSB first. The inversion makes each first toggle a rising LED input edge.
            const bool one = (grb & (0x800000u >> bit)) != 0;
            const auto slot = (led * 24 + bit) * 5;
            waveform[slot] = pin;
            waveform[slot + 1] = one ? 0 : pin;
            waveform[slot + 2] = 0;
            waveform[slot + 3] = one ? pin : 0;
            waveform[slot + 4] = 0;
        }
    }
}

} // namespace mizunagi
