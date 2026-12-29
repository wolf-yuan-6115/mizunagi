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

#include "suites.hpp"

#include "audio/audio.hpp"
#include "controls/controls.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>

namespace mizunagi::tests {
namespace {

void ring_test()
{
    PcmRing ring;
    std::array packet{StereoFrame{std::numeric_limits<std::int32_t>::min(), 0x12345679},
                      StereoFrame{17, -9}, StereoFrame{-1, 1}};
    std::array<StereoFrame, 4> output{};
    const auto data = std::as_bytes(std::span{packet});
    assert(!ring.write(data.first(7)));
    for (unsigned i = 0; i <= PcmRing::capacity / packet.size(); ++i) {
        assert(ring.write(data));
        assert(ring.read(output) == packet.size());
        assert(output[0].left == packet[0].left && output[0].right == packet[0].right);
        assert(output[2].left == -1 && output[2].right == 1);
        assert(output[3].left == 0 && output[3].right == 0);
    }
    for (unsigned i = 0; i < PcmRing::capacity / packet.size(); ++i) {
        assert(ring.write(data));
    }
    assert(!ring.write(data));
    assert(ring.write(data.first((PcmRing::capacity % packet.size()) * sizeof(StereoFrame))));
    assert(ring.size() == PcmRing::capacity);
    assert(!ring.write(data.first(sizeof(StereoFrame))));
    ring.reset();
    assert(ring.size() == 0 && ring.read(output) == 0);
}

void packet_to_block_test()
{
    PcmRing ring;
    std::array<StereoFrame, max_packet_bytes / sizeof(StereoFrame)> packet;
    std::array<StereoFrame, max_block_frames> output;
    for (const auto& rate : rates) {
        ring.reset();
        auto block = std::span{output}.first(rate.block_frames());
        int sent = 0;
        int received = 0;
        unsigned phase = 0;
        // Vary packet sizes and cross the ring boundary with both cursors.
        for (unsigned i = 0; i < 2400; ++i) {
            phase += rate.hz;
            auto frames = std::span{packet}.first(phase / 8000);
            phase %= 8000;
            for (auto& frame : frames) {
                frame = {sent, ~sent};
                ++sent;
            }
            assert(ring.write(std::as_bytes(frames)));
            if (ring.size() >= block.size()) {
                assert(ring.read(block) == block.size());
                for (const auto& frame : block) {
                    assert(frame.left == received && frame.right == ~received);
                    ++received;
                }
            }
        }
        assert(ring.size() == static_cast<unsigned>(sent - received));
        assert(ring.read(block) == static_cast<unsigned>(sent - received));
        for (const auto& frame : block.subspan(sent - received)) {
            assert(frame.left == 0 && frame.right == 0);
        }
    }
}

void buffering_test()
{
    assert(PcmRing::capacity == 2048);
    for (const auto& rate : rates) {
        const auto prefill = PcmRing::prefill_frames(rate);
        assert(prefill == 3 * rate.block_frames());
        assert(prefill + 8 * rate.packet_bytes() / sizeof(StereoFrame) <= PcmRing::capacity);
        const auto target = rate.target_frames();
        assert(target == 2 * rate.block_frames());
        assert(prefill - rate.block_frames() == target);

        // Check the fill correction independently of the long-term clock estimate.
        const auto feedback_at = [&](unsigned queued) {
            Feedback feedback;
            feedback.reset(rate);
            feedback.sample(0, 0, queued);
            return feedback.sample(8, rate.block_frames(), queued);
        };
        const auto nominal = Feedback::nominal(rate.hz);
        assert(feedback_at(target - rate.block_frames()) > nominal);
        assert(feedback_at(target) == nominal);
        assert(feedback_at(target + rate.block_frames()) < nominal);
    }
}

void timing_test()
{
    AudioTiming timing;
    timing.start(0x3ffc);
    for (unsigned i = 0; i < 7; ++i) {
        timing.enqueue(24, i == 3 ? 1800 : 900);
    }
    // One lost interval across the 14-bit USB counter wrap, then no packets.
    timing.advance(4);
    assert(timing.intervals == 8 && timing.packets == 7 && timing.received == 168);
    assert(timing.max_rearm_cycles == 1800);
    timing.consume(192, 168);
    timing.advance(12);
    timing.consume(192, 0);
    assert(timing.intervals == 16 && timing.requested == 384 && timing.missing == 216);
    timing.start(100);
    timing.advance(108);
    assert(timing.intervals == 8 && timing.packets == 0 && timing.received == 0);
    assert(timing.requested == 0 && timing.missing == 0 && timing.max_rearm_cycles == 0);
}

void clock_test()
{
    for (const auto& rate : rates) {
        const auto pll = rate.family_441 ? 722534400u : 786432000u;
        assert(pll / (8u * rate.bit_clock_divider) == 64 * rate.hz);
        assert(rate.packet_bytes() <= 392);
        assert(find_rate(rate.hz) == &rate);
        Feedback feedback;
        // Include windows that overshoot 4096 microframes at the last SOF.
        for (unsigned step = 1; step <= 12; ++step) {
            feedback.reset(rate);
            const unsigned window = (4096 + step - 1) / step * step;
            unsigned frames = 0;
            std::uint32_t actual = 0;
            for (unsigned tick = 0; tick <= window; tick += step) {
                frames = tick * rate.hz / 8000;
                actual = feedback.sample(tick, frames % (2 * rate.block_frames()), rate.target_frames());
            }
            const auto initial = static_cast<int>(Feedback::nominal(rate.hz));
            const auto estimate = static_cast<int>((std::uint64_t{frames} << 16) / window);
            assert(static_cast<int>(actual) == initial + (estimate - initial) / 2);
        }
        feedback.reset(rate);
        std::uint32_t measured = 0;
        for (unsigned index = 0; index < 40000; ++index) {
            // A DAC ticking 500 ppm faster than the USB host.
            const auto frames = static_cast<unsigned>(std::uint64_t{index} * rate.hz * 10005 / 80000000);
            measured = feedback.sample((index + 16380) & 0x3fff, frames % (2 * rate.block_frames()),
                                       rate.target_frames());
        }
        const double nominal = Feedback::nominal(rate.hz);
        assert(std::abs(measured / nominal - 1.0005) < 0.00011);
        assert(feedback.sample(8, 0, rate.target_frames()) > 0);
        feedback.reset(rate);
        assert(feedback.sample(1, 0, 0) == Feedback::nominal(rate.hz));
    }
    assert(Feedback::nominal(384000) == (48u << 16));
    assert(find_rate(32000) == nullptr);
}

void volume_test()
{
    Volume full_range(0);
    assert(full_range.usb_maximum() == 0);
    full_range.set_usb_volume(0);
    assert(full_range.attenuation() == 0 && !full_range.step(true));
    assert(full_range.startup_code() == startup_attenuation);

    Volume bench(120);
    assert(bench.attenuation() == 241 && bench.startup_code() == 241);
    assert(bench.usb_volume() == -241 * db_step);
    bench.set_usb_volume(-80 * 256);
    assert(bench.attenuation() == 160 && bench.startup_code() == 160);
    bench.set_usb_volume(-127 * 256);
    assert(bench.attenuation() == 254 && bench.startup_code() == 254);

    Volume narrow(254);
    assert(narrow.attenuation() == 255);
    assert(narrow.step(true) && narrow.attenuation() == 254 && !narrow.step(true));

    Volume volume(40);
    assert(volume.usb_volume() == -233 * db_step);
    assert(volume.usb_maximum() == -20 * 256);
    volume.set_usb_volume(-63 * 256);
    assert(volume.attenuation() == 126 && volume.startup_code() == 126);
    assert(volume.step(true) && volume.usb_volume() == -62 * 256);
    volume.set_usb_volume(0);
    assert(volume.attenuation() == 40 && !volume.step(true));
    assert(volume.startup_code() == startup_attenuation);
    volume.set_mute(true);
    assert(volume.muted());
    volume.set_mute(false);
    assert(!volume.muted() && volume.usb_volume() == -20 * 256);
}

void stereo_peak_test()
{
    StereoPeak peak;
    assert(peak.sample_at_hz(0xfffffff8, vu_refresh_hz) == 0);
    constexpr std::array left{StereoFrame{-400, 0}};
    constexpr std::array right{StereoFrame{0, 600}};
    peak.add(std::as_bytes(std::span{left}));
    assert(peak.sample_at_hz(0, vu_refresh_hz) == 0);
    assert(peak.sample_at_hz(1, vu_refresh_hz) == 400);
    peak.add(std::as_bytes(std::span{right}));
    peak.add(std::as_bytes(std::span{left}));
    assert(peak.sample_at_hz(9, vu_refresh_hz) == 600);
    constexpr std::array opposite{StereoFrame{12345, -12345}};
    peak.add(std::as_bytes(std::span{opposite}));
    assert(peak.sample_at_hz(17, vu_refresh_hz) == 12345);
    constexpr std::array full{StereoFrame{std::numeric_limits<std::int32_t>::max(),
                                          std::numeric_limits<std::int32_t>::min()}};
    peak.add(std::as_bytes(std::span{full}));
    assert(peak.sample_at_hz(26, vu_refresh_hz) == 0x80000000u);
    assert(peak.sample_at_hz(34, vu_refresh_hz) == 0);
    peak.add(std::as_bytes(std::span{full}));
    peak.reset();
    assert(peak.sample_at_hz(35, vu_refresh_hz) == 0);
    peak.add(std::as_bytes(std::span{right}));
    assert(peak.sample_at_hz(83, vu_refresh_hz) == 600); // One peak after a delayed poll.
    assert(peak.sample_at_hz(83, vu_refresh_hz) == 600);
    assert(peak.sample_at_hz(85, vu_refresh_hz) == 0);
    peak.add(std::as_bytes(std::span{left}));
    assert(peak.sample_at_hz(5000, vu_refresh_hz) == 400);
    assert(peak.sample_at_hz(5008, vu_refresh_hz) == 400);
    assert(peak.sample_at_hz(5009, vu_refresh_hz) == 0);
}

} // namespace

void test_audio()
{
    ring_test();
    packet_to_block_test();
    buffering_test();
    timing_test();
    clock_test();
    volume_test();
    stereo_peak_test();
}

} // namespace mizunagi::tests
