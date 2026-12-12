#include "audio.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace mizunagi {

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

    const unsigned index = write & (capacity - 1);
    const unsigned first = std::min(count, capacity - index);
    std::memcpy(&frames_[index], packet.data(), first * sizeof(StereoFrame));
    if (first != count) {
        std::memcpy(frames_.data(), packet.data() + first * sizeof(StereoFrame),
                    (count - first) * sizeof(StereoFrame));
    }
    write_.store(write + count, std::memory_order_release);
    return true;
}

unsigned PcmRing::read(std::span<StereoFrame> output)
{
    const unsigned read = read_.load(std::memory_order_relaxed);
    const unsigned write = write_.load(std::memory_order_acquire);
    const unsigned count = std::min<unsigned>(output.size(), write - read);
    const unsigned index = read & (capacity - 1);
    const unsigned first = std::min(count, capacity - index);
    if (first != 0) {
        std::memcpy(output.data(), &frames_[index], first * sizeof(StereoFrame));
    }
    if (first != count) {
        std::memcpy(output.data() + first, frames_.data(), (count - first) * sizeof(StereoFrame));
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
                const auto estimate = static_cast<std::int32_t>(
                    (std::uint64_t{elapsed_samples_} << 16) / elapsed_microframes_);
                const auto nominal = static_cast<std::int32_t>(nominal_);
                const auto bound = nominal / 1000;
                measured_ += (std::clamp(estimate, nominal - bound, nominal + bound) - measured_) / 2;
                elapsed_microframes_ = 0;
                elapsed_samples_ = 0;
            }
            const auto fill_error = static_cast<int>(2 * block_frames_) - static_cast<int>(queued);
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

std::uint8_t volume_bar(std::uint8_t attenuation, std::uint8_t loudest)
{
    const unsigned range = 255 - loudest;
    const unsigned level = 255 - std::max(attenuation, loudest);
    return range == 0 ? 0 : static_cast<std::uint8_t>((10 * level + range - 1) / range);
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

std::array<std::uint32_t, 10 * 24 * 5> led_waveform(std::uint8_t lit, std::uint32_t pin)
{
    // The GPIO starts high and is inverted at the LED. Toggle at the start
    // of every symbol and at 250 ns (zero) or 750 ns (one).
    std::array<std::uint32_t, 10 * 24 * 5> waveform{};
    for (unsigned led = 0; led < 10; ++led) {
        for (unsigned bit = 0; bit < 24; ++bit) {
            const bool one = led < lit && (51 & (0x80 >> (bit % 8))) != 0;
            const auto slot = (led * 24 + bit) * 5;
            waveform[slot] = pin;
            waveform[slot + (one ? 3 : 1)] = pin;
        }
    }
    return waveform;
}

} // namespace mizunagi
