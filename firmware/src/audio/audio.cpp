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

#include "audio.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace mizunagi {

void StereoPeak::add(std::span<const std::byte> packet)
{
    static_assert(std::endian::native == std::endian::little);
    const auto magnitude = [](std::int32_t sample) {
        const auto bits = static_cast<std::uint32_t>(sample);
        return sample < 0 ? 0u - bits : bits;
    };
    auto peak = pending_;
    for (std::size_t offset = 0; offset < packet.size(); offset += sizeof(StereoFrame)) {
        StereoFrame frame;
        std::memcpy(&frame, packet.data() + offset, sizeof(frame));
        peak = std::max(peak, std::max(magnitude(frame.left), magnitude(frame.right)));
    }
    pending_ = peak;
}

std::uint32_t StereoPeak::sample_at_hz(std::uint32_t now, unsigned hz)
{
    // Carry fractional windows across millisecond ticks (9, 8, 8 ms at 120 Hz).
    // After a stall, publish the accumulated peak once and skip missed windows.
    const auto elapsed = now - sampled_at_;
    if (sampled_ && elapsed < 1000) {
        const auto phase = phase_ + elapsed * hz;
        if (phase < 1000) {
            return displayed_;
        }
        phase_ = phase % 1000;
    } else {
        phase_ = 0;
    }
    sampled_at_ = now;
    sampled_ = true;
    displayed_ = pending_;
    pending_ = 0;
    return displayed_;
}

bool PcmRing::write(std::span<const std::byte> packet)
{
    static_assert(std::endian::native == std::endian::little);
    if (packet.empty()) {
        return true;
    }
    if (packet.size() % sizeof(StereoFrame) != 0 || packet.size() > max_packet_bytes) {
        return false;
    }

    const unsigned write = write_.load(std::memory_order_relaxed);
    const unsigned read = read_.load(std::memory_order_acquire);
    const unsigned count = packet.size() / sizeof(StereoFrame);
    if (count > capacity - (write - read)) {
        return false;
    }

    // Fixed-size copies inline as word transfers. The nano libc variable-size
    // memcpy copies byte by byte, which is costly in non-cacheable OCRAM.
    for (unsigned i = 0; i < count; ++i) {
        std::memcpy(&frames_[(write + i) & (capacity - 1)], packet.data() + i * sizeof(StereoFrame),
                    sizeof(StereoFrame));
    }
    write_.store(write + count, std::memory_order_release);
    return true;
}

unsigned PcmRing::read(std::span<StereoFrame> output)
{
    const unsigned read = read_.load(std::memory_order_relaxed);
    const unsigned write = write_.load(std::memory_order_acquire);
    const unsigned count = std::min<unsigned>(output.size(), write - read);
    // Keep the entire block owned by the reader until the copy is complete.
    for (unsigned i = 0; i < count; ++i) {
        output[i] = frames_[(read + i) & (capacity - 1)];
    }
    read_.store(read + count, std::memory_order_release);
    std::ranges::fill(output.subspan(count), StereoFrame{});
    return count;
}

unsigned PcmRing::size() const
{
    const unsigned read = read_.load(std::memory_order_acquire);
    const unsigned write = write_.load(std::memory_order_acquire);
    return std::min(write - read, capacity);
}

void PcmRing::reset()
{
    read_.store(0, std::memory_order_relaxed);
    write_.store(0, std::memory_order_relaxed);
}

void Feedback::reset(const Rate& rate)
{
    *this = {};
    block_frames_ = rate.block_frames();
    target_frames_ = static_cast<int>(rate.target_frames());
    nominal_ = nominal(rate.hz);
    measured_ = static_cast<std::int32_t>(nominal_);
}

std::uint32_t Feedback::sample(unsigned microframe, unsigned position, unsigned queued)
{
    if (have_sample_) {
        const unsigned elapsed = (microframe - last_microframe_) & 0x3fff;
        const unsigned cycle = 2 * block_frames_;
        if (elapsed > 12) {
            // A missed sampling interval can hide a full turn of the DMA ring.
            elapsed_microframes_ = 0;
            elapsed_samples_ = 0;
        } else if (elapsed != 0) {
            elapsed_microframes_ += elapsed;
            elapsed_samples_ += (position + cycle - last_position_) % cycle;
            if (elapsed_microframes_ >= 4096) {
                // Keep 16.16 division in the ISR without calling a flash-resident
                // 64-bit helper. The remainder is below 4108 microframes.
                const auto whole = elapsed_samples_ / elapsed_microframes_;
                const auto remainder = elapsed_samples_ % elapsed_microframes_;
                const auto estimate = static_cast<std::int32_t>(
                    (whole << 16) + (remainder << 16) / elapsed_microframes_);
                const auto nominal = static_cast<std::int32_t>(nominal_);
                const auto bound = nominal / 1000;
                measured_ += (std::clamp(estimate, nominal - bound, nominal + bound) - measured_) / 2;
                elapsed_microframes_ = 0;
                elapsed_samples_ = 0;
            }
            const auto fill_error = target_frames_ - static_cast<int>(queued);
            fill_q8_ += (fill_error * 256 - fill_q8_) * static_cast<int>(elapsed) / 1024;
        }
        if (elapsed != 0) {
            last_microframe_ = microframe;
            last_position_ = position;
        }
    } else {
        last_microframe_ = microframe;
        last_position_ = position;
    }
    have_sample_ = true;
    const auto bound = static_cast<std::int32_t>(nominal_ / 1000);
    const auto correction = std::clamp(fill_q8_ * 256 / 8000, -bound, bound);
    return static_cast<std::uint32_t>(measured_ + correction);
}

std::uint8_t usb_attenuation(std::int16_t volume, std::uint8_t loudest)
{
    const int attenuation = (-static_cast<int>(volume) + db_step / 2) / db_step;
    return static_cast<std::uint8_t>(std::clamp(attenuation, static_cast<int>(loudest), 255));
}

// Start one tenth of the way through the volume bar's range, at the nearest DAC step.
Volume::Volume(std::uint8_t loudest)
    : loudest_(loudest), attenuation_(255 - (255 - loudest + 5) / 10)
{
}

std::uint8_t Volume::startup_code() const
{
    return std::max(startup_attenuation, attenuation());
}

void Volume::set_usb_volume(std::int16_t value)
{
    attenuation_.store(usb_attenuation(value, loudest_), std::memory_order_relaxed);
}

bool Volume::step(bool louder)
{
    auto previous = attenuation_.load(std::memory_order_relaxed);
    for (;;) {
        const auto next = static_cast<unsigned>(
            std::clamp(static_cast<int>(previous) + (louder ? -2 : 2), static_cast<int>(loudest_), 255));
        if (next == previous) {
            return false;
        }
        if (attenuation_.compare_exchange_weak(previous, next, std::memory_order_relaxed)) {
            return true;
        }
    }
}

} // namespace mizunagi
