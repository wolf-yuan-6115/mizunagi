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

#include "analysis.hpp"
#include "arm_const_structs.h"

#include <cmath>

namespace mizunagi::analysis {
Analyzer analyzer;
namespace {
constexpr unsigned n = 256, octaves = 9;
constexpr float pi = 3.14159265359f;
__attribute__((section(".dma"))) Pair history[octaves][n];
alignas(8) float scratch[2 * n];
float window[n];
unsigned positions[octaves], first;
struct Range {
    Byte octave, begin, end;
} ranges[spectrum_bands];

// Half-band polyphase decimator. For each odd input, the even phase
// contributes exactly one delayed sample. Mirror only the odd phase so
// every symmetric tap pair can use fixed offsets without wrapping.
template <unsigned half> struct HalfBand {
    static constexpr unsigned width = 2 * half;
    float coefficients[half];

    struct Delay {
        Pair even[half], odd[2 * width];
        unsigned pos;
        bool second;
    };

    void initialize()
    {
        constexpr unsigned centre = width - 1;
        float sum = 0;
        for (unsigned i = 1; i <= centre; i += 2) {
            float angle = pi * i / centre;
            float v = (i & 2 ? -1.f : 1.f) * (.42f + .5f * std::cos(angle) + .08f * std::cos(2 * angle)) / i;
            coefficients[i / 2] = v;
            sum += v;
        }
        for (auto& v : coefficients)
            v *= .25f / sum;
    }

    bool step(Delay& delay, Pair& x) const
    {
        const unsigned pos = delay.pos;
        delay.second = !delay.second;
        if (delay.second) {
            delay.even[pos % half] = x;
            return false;
        }
        delay.odd[pos] = delay.odd[pos + width] = x;
        delay.pos = pos + 1 == width ? 0 : pos + 1;

        // The centre tap needs the even sample from half - 1 pairs ago.
        const auto mid = delay.even[(pos + 1) % half];
        const auto* samples = delay.odd + pos + 1;
        Pair y{mid.l * .5f, mid.r * .5f};
        for (unsigned i = 0; i < half; ++i) {
            const auto a = samples[half - 1 - i], b = samples[half + i];
            y.l += (a.l + b.l) * coefficients[i];
            y.r += (a.r + b.r) * coefficients[i];
        }
        x = y;
        return true;
    }
};

// Keep the original 31 taps for each octave and 95 taps for the final
// decimation into the 44.1/48 kHz octave (narrowest transition).
HalfBand<8> narrow;
HalfBand<24> wide;
HalfBand<8>::Delay regular[11];
HalfBand<24>::Delay final_stage;

Byte level(float power)
{
    if (!(power > 1e-12f))
        return 0;
    return static_cast<Byte>(std::min(240.f, 240.5f + 20 * std::log10(power)));
}

} // namespace

bool Analyzer::Timer::due(Word now, Word& missed)
{
    const auto count = (now - start) * spectrum_hz / 1000;
    if (count == frames)
        return false;
    missed += count - frames - 1;
    frames = count;
    if (frames >= spectrum_hz) {
        start += frames / spectrum_hz * 1000;
        frames %= spectrum_hz;
    }
    return true;
}

Byte Analyzer::configure(const hid::Streams& streams, Word rate, Word now)
{
    Byte mask = rate ? streams.capture(0) | streams.capture(1) << 1 : 0;
    Byte reset = rate_ == rate ? mask ^ active_ : 3;
    for (unsigned i = 0; i < 2; ++i) {
        if (epochs_[i] != streams.epoch(i))
            reset |= 1u << i;
        epochs_[i] = streams.epoch(i);
    }
    active_ = mask;
    rate_ = rate;
    if (reset & 1)
        smooth_[0] = smooth_[1] = 0;
    if (reset & 2) {
        spectrum_timer_ = {now, 0};
        level_ = octaves;
        if (mask & 2)
            reset_spectrum(rate);
    }
    return reset;
}

void Analyzer::vu(hid::Streams& streams, Statistics stats, Word now, const LedFrame& frame)
{
    constexpr unsigned rgb_offset = 8;
    Byte data[rgb_offset + 3 * led_count]{};
    Byte flags = hid::led_frame_present;
    if (stats.samples) {
        const float alpha = 1 - std::exp(-float(stats.samples) / (rms_ms / 1000.f * rate_));
        for (unsigned i = 0; i < 2; ++i) {
            smooth_[i] += alpha * (stats.squares[i] / stats.samples - smooth_[i]);
            data[i] = level(smooth_[i]);
            data[i + 2] = level(stats.peaks[i] * stats.peaks[i]);
        }
        data[4] = stats.clips;
        flags |= hid::levels_valid;
        if (!stats.peaks[0] && !stats.peaks[1])
            flags |= hid::silence;
    }
    // HID uses RGB in strip index order, before the SPI encoder swaps R and G.
    auto* rgb = data + rgb_offset;
    for (const auto& pixel : frame) {
        *rgb++ = pixel.red;
        *rgb++ = pixel.green;
        *rgb++ = pixel.blue;
    }
    streams.publish(0, now, flags, data);
}

void Analyzer::reset_spectrum(Word rate)
{
    first = 0;
    while (rate > 48000) {
        ++first;
        rate /= 2;
    }
    fill_ = 0;
    dropped_ = capture.drops();
    received_ = false;
    std::ranges::fill(positions, 0);
    for (auto& delay : regular)
        delay = {};
    final_stage = {};
    for (auto& block : history)
        std::ranges::fill(block, Pair{});
    if (!window[n / 2]) {
        wide.initialize();
        narrow.initialize();
        for (unsigned i = 0; i < n; ++i)
            window[i] = .5f - .5f * std::cos(2 * pi * i / n);
    }
    float edge = 20;
    for (unsigned i = 0; i < spectrum_bands; ++i) {
        const float high = edge * 1.07460782832f; // 1000^(1/96)
        unsigned octave = 0;
        // Use the shortest window that covers at least two FFT bins per band.
        // Longer windows add substantial latency to bass transients.
        while (octave + 1 < octaves && (high - edge) * (n << octave) < 2.f * rate)
            ++octave;
        const float bins = float(n << octave) / rate;
        ranges[i] = {Byte(octave), Byte(std::ceil(edge * bins)), Byte(std::ceil(high * bins))};
        edge = high;
    }
}

void Analyzer::ingest(const Block& block)
{
    for (unsigned i = 0; i < block.count; ++i) {
        Pair value = block.pcm[i];
        for (unsigned stage = 0;; ++stage) {
            if (stage >= first) {
                unsigned o = stage - first;
                history[o][positions[o]++ & (n - 1)] = value;
                if (o == octaves - 1) {
                    if (fill_ < n)
                        ++fill_;
                    break;
                }
            }
            if (stage + 1 == first) {
                if (!wide.step(final_stage, value))
                    break;
            } else if (!narrow.step(regular[stage], value))
                break;
        }
    }
}

void Analyzer::transform(unsigned o)
{
    // Pack L+iR. Summing mirrored bin powers cancels the cross terms
    // even when the stereo channels have opposite polarity.
    static_assert(n == 256);
    for (unsigned i = 0; i < n; ++i) {
        const auto x = history[o][(positions[o] + i) & (n - 1)];
        scratch[2 * i] = x.l * window[i];
        scratch[2 * i + 1] = x.r * window[i];
    }
    arm_cfft_f32(&arm_cfft_sR_f32_len256, scratch, 0, 1);
    auto norm = [](unsigned k) {
        const auto re = scratch[2 * k], im = scratch[2 * k + 1];
        return re * re + im * im;
    };
    for (unsigned i = 0; i < spectrum_bands; ++i) {
        const auto range = ranges[i];
        if (range.octave != o)
            continue;
        float power = 0;
        for (unsigned k = range.begin; k < range.end; ++k)
            power += norm(k) + norm(n - k);
        // Parseval, mean of two channels, periodic Hann mean-square 3/8.
        levels_[i] = level(power * (4.f / (3 * n * n)));
    }
}

void Analyzer::service(hid::Streams& streams, Word now)
{
    if (!(active_ & 2))
        return;
    // Finish the current FFTs from the contiguous pre-gap history.
    // Cancelling on every overflow can starve the display indefinitely.
    const bool gap = capture.drops() != dropped_;
    if (gap && level_ == octaves) {
        capture.discard();
        reset_spectrum(rate_);
        // Don't replace the completed frame with an empty report if the
        // next deadline coincides with clearing the discontinuity.
        spectrum_timer_.due(now, missed_);
        ++missed_;
        return;
    }
    if (const auto* block = gap ? nullptr : capture.front()) {
        ingest(*block);
        received_ = true;
        capture.pop();
    }
    const bool due = spectrum_timer_.due(now, missed_);
    if (due && level_ != octaves) {
        // Skip this deadline so the previous frame can finish.
        ++missed_;
    } else if (due) {
        if (!received_) {
            streams.publish(1, now, 0, {});
            return;
        }
        received_ = false;
        // A cold one-shot needs the bass window to contain more than its
        // nearly zero Hann tail. Leave time for both reports before expiry.
        if (!streams.subscribed(1) && fill_ < 3 * n / 4)
            return;
        level_ = 0;
        frame_time_ = now;
    }
    // One FFT per foreground slice bounds the work and guarantees progress
    // even when the next DMA block arrived while ingesting this one.
    if (level_ == octaves)
        return;
    transform(level_++);
    if (level_ == octaves) {
        const bool silence = std::ranges::all_of(levels_, [](Byte b) { return !b; });
        const Byte flags = hid::levels_valid | (fill_ < n ? hid::warming_up : 0) | (silence ? hid::silence : 0);
        streams.publish(1, frame_time_, flags, levels_);
    }
}
} // namespace mizunagi::analysis
