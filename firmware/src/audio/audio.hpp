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

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace mizunagi {

struct Rate {
    std::uint32_t hz;
    bool family_441;
    unsigned bit_clock_divider;

    constexpr unsigned block_frames() const { return (hz + 999) / 1000; }
    constexpr unsigned target_frames() const { return 2 * block_frames(); }
    constexpr unsigned packet_bytes() const { return ((hz + 7999) / 8000 + 1) * 8; }
};

inline constexpr std::array rates{
    Rate{44100, true, 32}, Rate{48000, false, 32}, Rate{88200, true, 16},
    Rate{96000, false, 16}, Rate{176400, true, 8}, Rate{192000, false, 8},
    Rate{352800, true, 4}, Rate{384000, false, 4},
};
inline constexpr unsigned max_packet_bytes = rates.back().packet_bytes();
inline constexpr unsigned max_block_frames = rates.back().block_frames();

constexpr const Rate* find_rate(std::uint32_t hz)
{
    for (const auto& rate : rates) {
        if (rate.hz == hz) {
            return &rate;
        }
    }
    return nullptr;
}

struct StereoFrame {
    std::int32_t left;
    std::int32_t right;
};

static_assert(sizeof(StereoFrame) == 8);
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);

// One SAI run. Compare nonempty USB OUT packets with elapsed 125 us
// intervals, and frames queued with DMA demand after the initial prefill.
struct AudioTiming {
    std::uint32_t intervals{};
    std::uint32_t packets{};
    std::uint32_t received{};
    std::uint32_t requested{};
    std::uint32_t missing{};
    std::uint32_t max_rearm_cycles{};
    std::uint32_t max_refill_cycles{};

    void start(unsigned microframe)
    {
        *this = {};
        previous_ = microframe;
    }

    void advance(unsigned microframe)
    {
        // Sample each DMA block, including prefill and gaps in OUT traffic.
        intervals += (microframe - previous_) & 0x3fff;
        previous_ = microframe;
    }

    void enqueue(unsigned frames, std::uint32_t cycles)
    {
        ++packets;
        received += frames;
        max_rearm_cycles = std::max(max_rearm_cycles, cycles);
    }

    void consume(unsigned frames, unsigned copied)
    {
        requested += frames;
        missing += frames - copied;
    }

private:
    unsigned previous_{};
};

class StereoPeak {
public:
    // The caller supplies complete stereo frames and serializes producer and consumer access.
    void add(std::span<const std::byte> packet);
    std::uint32_t sample_at_hz(std::uint32_t now, unsigned hz);
    void reset() { *this = {}; }

private:
    std::uint32_t pending_{};
    std::uint32_t displayed_{};
    std::uint32_t sampled_at_{};
    std::uint16_t phase_{}; // Thousandths of a peak window.
    bool sampled_{};
};

class PcmRing {
public:
    static constexpr unsigned capacity = 2048;
    static_assert((capacity & (capacity - 1)) == 0); // Index wrap uses a mask.

    static constexpr unsigned prefill_frames(const Rate& rate)
    {
        // Leave the target queued after the first DMA refill.
        return rate.target_frames() + rate.block_frames();
    }

    // USB produces whole packets. DMA consumes whole frames, including at wrap.
    bool write(std::span<const std::byte> packet);
    unsigned read(std::span<StereoFrame> output);
    unsigned size() const;
    void reset(); // Both interrupts must be quiescent.

private:
    std::array<StereoFrame, capacity> frames_{};
    std::atomic<std::uint32_t> read_{};
    std::atomic<std::uint32_t> write_{};
};

class Feedback {
public:
    static constexpr std::uint32_t nominal(std::uint32_t rate)
    {
        return static_cast<std::uint32_t>((std::uint64_t{rate} * 65536 + 4000) / 8000);
    }

    void reset(const Rate& rate);
    // 'position' is the DMA position in stereo frames across its two cyclic blocks.
    std::uint32_t sample(unsigned microframe, unsigned position, unsigned queued);

private:
    unsigned block_frames_{};
    int target_frames_{};
    std::uint32_t nominal_{};
    std::int32_t measured_{};
    std::int32_t fill_q8_{};
    unsigned last_microframe_{};
    unsigned last_position_{};
    unsigned elapsed_microframes_{};
    unsigned elapsed_samples_{};
    bool have_sample_{};
};

inline constexpr std::uint8_t startup_attenuation = 120;
inline constexpr int db_step = 128; // USB volume is signed in units of 1/256 dB.

std::uint8_t usb_attenuation(std::int16_t volume, std::uint8_t loudest);

class Volume {
public:
    explicit Volume(std::uint8_t loudest);

    std::uint8_t startup_code() const;
    std::uint8_t attenuation() const { return attenuation_.load(std::memory_order_relaxed); }
    std::int16_t usb_volume() const { return -attenuation() * db_step; }
    std::int16_t usb_maximum() const { return -loudest_ * db_step; }
    bool muted() const { return muted_.load(std::memory_order_relaxed); }
    void set_mute(bool mute) { muted_.store(mute, std::memory_order_relaxed); }
    void set_usb_volume(std::int16_t value);
    bool step(bool louder);

private:
    std::uint8_t loudest_;
    std::atomic<std::uint32_t> attenuation_{};
    std::atomic<bool> muted_{};
};

} // namespace mizunagi
