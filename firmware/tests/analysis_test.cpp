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

#include "audio/analysis.hpp"
#include "audio/equalizer.hpp"
#include "usb/pcm.hpp"
#include "usb/usb_hid.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace mizunagi::tests {
using namespace analysis;
namespace {
struct Result {
    std::array<Byte, 96> spectrum{};
    Byte left{}, right{}, peak{}, flags{};
    unsigned vu{}, frames{}, onset_ms{};
};

Result measure(unsigned hz, double tone, bool single = false, bool filter = false, Byte sources = 0,
               bool fragmented = false)
{
    hid::Streams streams;
    Analyzer a{};
    hid::Report r{16, 1, hid::subscribe, 0, 1};
    r.put(0, 3, 1);
    r.put(1, sources, 1);
    auto out = r.reply();
    assert(streams.command(r, out, 0, true, true) == hid::ok);
    auto reset = a.configure(streams, hz, 0);
    capture.configure(a.active(), sources, reset);
    Result result;
    eq::Processor dsp{};
    eq::Profile profile{};
    profile.manual = 1;
    profile.bands[0] = {eq::peak, 1, 100, 100, -600};
    assert(dsp.prepare(profile, hz, false));
    StereoFrame samples[max_block_frames]{};
    LedRefresh refresh;
    assert(refresh.due(0));
    unsigned count = 0;
    for (unsigned ms = 1; ms <= 2000; ++ms) {
        streams.expire(ms);
        if (ms % 500 == 0) {
            hid::Report renew{16, 1, hid::ping, 0, 2};
            hid::write(renew.data() + 8, streams.owner());
            renew.put(0, 3, 1);
            auto ack = renew.reply();
            assert(streams.command(renew, ack, ms, true, true) == hid::ok);
        }
        unsigned size = ms * hz / 1000 - count;
        for (unsigned i = 0; i < size; ++i) {
            const auto x = std::int32_t(std::sin(2 * std::numbers::pi * tone * count++ / hz) * 1073741824.);
            samples[i] = {x, single ? 0 : -x};
        }
        auto block = std::span{samples}.first(size);
        auto push = [&](std::span<StereoFrame> frames) {
            capture.push(frames, 0);
            if (filter)
                dsp.process(frames);
            capture.push(frames, 1);
        };
        if (fragmented) {
            // Queue three fragments before servicing. Odd boundaries must
            // carry the half-band phase through the next capture.
            push(block.first(13));
            push(block.subspan(13, 17));
            push(block.subspan(30));
            // Service the first two fragments before the millisecond tick
            // so both FFT windows end on the same input sample.
            a.service(streams, ms - 1);
            a.service(streams, ms - 1);
        } else {
            push(block);
        }
        if (refresh.due(ms))
            a.vu(streams, capture.take(), ms, {});
        for (int j = 0; j < 9; ++j)
            a.service(streams, ms);
        while (auto report = streams.next()) {
            assert(report->at(1) == ((sources >> (report->at(0) - 2)) & 1));
            const auto* p = report->payload();
            if (report->at(0) == 2) {
                ++result.vu;
                result.left = p[0];
                result.right = p[1];
                result.peak = p[2];
            } else {
                const auto part = report->at(2);
                if (part)
                    ++result.frames;
                result.flags = report->at(3);
                std::copy_n(p, 48, result.spectrum.begin() + 48 * part);
                if (part && !result.onset_ms && *std::ranges::max_element(result.spectrum) >= 216)
                    result.onset_ms = ms; // First complete frame reaching -12 dBFS.
            }
            streams.delivered();
        }
    }
    assert(result.vu == 240 && result.frames == 120 && a.missed() == 0);
    streams.reset();
    reset = a.configure(streams, hz, 2001);
    capture.configure(a.active(), 0, reset);
    capture.push(samples, 0);
    assert(!capture.front() && !capture.take().samples && !streams.capture(0));
    return result;
}

void test_led_reports()
{
    hid::Streams streams;
    hid::Report request{hid::feature, hid::revision, hid::subscribe, 0, 1};
    request.put(0, 1, 2);
    auto ack = request.reply();
    assert(streams.command(request, ack, 0, true, false) == hid::ok);
    Analyzer engine{};
    engine.configure(streams, 0, 0);
    assert(!engine.active() && streams.capture(0));

    LedDisplay display(0);
    LedRefresh refresh;
    unsigned sequence = 0;
    for (unsigned ms = 0; ms <= 1400; ++ms) {
        // Boot into idle, wake the volume bar, then play muted PCM.
        const bool muted = ms >= 1000;
        const auto button = ms == 800 ? DisplayButton::volume : DisplayButton::none;
        const auto link = muted ? DisplayLink::streaming : DisplayLink::idle;
        const auto frame = display.update(ms, link, button, 18, muted, 0);
        if (ms == 1000) {
            streams.discontinuity();
            engine.configure(streams, 48000, ms);
        }
        if (!refresh.due(ms))
            continue;
        Statistics stats{};
        if (muted)
            stats.samples = 384; // Valid silent PCM, unlike an idle sink.
        engine.vu(streams, stats, ms, frame);
        const auto* packet = streams.next();
        assert(packet && packet->at(0) == 2 && packet->at(3) == (muted ? 0x0d : 0x08));
        assert(hid::read(packet->data() + 4) == ack.session());
        assert(hid::read(packet->data() + 8) == ++sequence && hid::read(packet->data() + 12) == ms);
        for (unsigned i = 16; i < 24; ++i)
            assert(packet->at(i) == 0);
        for (unsigned i = 0; i < led_count; ++i) {
            assert(packet->at(24 + 3 * i) == frame[i].red);
            assert(packet->at(25 + 3 * i) == frame[i].green);
            assert(packet->at(26 + 3 * i) == frame[i].blue);
        }
        for (unsigned i = 54; i < 64; ++i)
            assert(packet->at(i) == 0);
        if (ms == 0)
            assert(frame.back().blue && frame.back().red); // Boot sweep starts at LED 9.
        if (ms == 900)
            assert((frame.front() == Rgb{51, 0, 0}));
        if (ms == 1200)
            assert((frame.front() == Rgb{0, 51, 0}));
        streams.delivered();
    }
    assert(sequence == 169 && !streams.drops());
    streams.expire(1500);
    assert(!streams.capture(0));

    // An LED frame alone must neither consume the one-shot sequence nor release its owner.
    request[2] = hid::once;
    ack = request.reply();
    assert(streams.command(request, ack, 1501, true, false) == hid::unavailable);
    assert(streams.command(request, ack, 1502, true, true) == hid::ok);
    engine.configure(streams, 48000, 1502);
    engine.vu(streams, {}, 1509, {});
    assert(!streams.next() && streams.capture(0));
    engine.vu(streams, {.samples = 384}, 1517, {});
    const auto* packet = streams.next();
    assert(packet && packet->at(3) == 0x0d && hid::read(packet->data() + 8) == hid::read(ack.payload() + 4));
    streams.delivered();
    assert(!streams.owner());
}

void test_continuous_capture()
{
    // Model a DMA producer one block ahead of the foreground.
    // Every octave must make progress even when the queue never empties.
    hid::Streams streams;
    hid::Report request{16, 1, hid::subscribe, 0, 1};
    request.put(0, 3, 1);
    request.put(1, 2, 1);
    auto reply = request.reply();
    assert(streams.command(request, reply, 0, true, true) == hid::ok);
    Analyzer engine{};
    const auto reset = engine.configure(streams, 384000, 0);
    capture.configure(engine.active(), streams.sources(), reset);
    StereoFrame block[max_block_frames]{};
    block[17] = {INT32_MAX, INT32_MIN};
    capture.push(block, 1);
    LedRefresh refresh;
    assert(refresh.due(0));
    constexpr unsigned poll_ms = (1u << (hid::interval(true) - 1)) / 8;
    unsigned frames = 0, vu = 0, samples = 0, part = 0;
    for (unsigned ms = 1; ms <= 1015; ++ms) {
        capture.push(block, 0);
        capture.push(block, 1);
        if (refresh.due(ms)) {
            const auto stats = capture.take();
            assert(stats.clips == 3);
            samples += stats.samples;
            engine.vu(streams, stats, ms, {});
        }
        engine.service(streams, ms);
        assert(capture.front());
        // Model a single interrupt IN endpoint shared by both meters.
        if (ms % poll_ms != 0)
            continue;
        if (const auto* packet = streams.next()) {
            assert((*packet)[3] & 1);
            const auto sequence = hid::read(packet->data() + 8);
            const auto timestamp = hid::read(packet->data() + 12);
            if ((*packet)[0] == hid::vu_report_id) {
                assert((*packet)[1] == 0 && sequence == vu + 1);
                assert((*packet)[3] == 0x09 && packet->payload()[4] == 3);
                ++vu;
            } else {
                assert((*packet)[0] == hid::spectrum_report_id && (*packet)[1] == 1);
                assert((*packet)[2] == part && sequence == frames + 1);
                assert(ms - timestamp <= 12); // Eight more FFT slices, then two USB polls.
                frames += part;
                part ^= 1;
            }
            streams.delivered();
        }
    }
    assert(frames == 60 && vu == 121 && !part);
    assert(!engine.missed() && !capture.drops() && !streams.drops());
    auto stats = capture.take();
    assert(samples + stats.samples == 1015 * max_block_frames && stats.clips == 3);
    streams.reset();
    capture.configure(0, 0, 3);
}

void test_spectrum_overflow()
{
    hid::Streams streams;
    hid::Report request{hid::feature, hid::revision, hid::subscribe, 0, 1};
    request.put(0, 2, 1);
    request.put(1, 2, 1);
    auto reply = request.reply();
    assert(streams.command(request, reply, 0, true, true) == hid::ok);
    Analyzer engine{};
    const auto reset = engine.configure(streams, 384000, 0);
    capture.configure(engine.active(), streams.sources(), reset);
    // Reconstruct a millisecond of 384 kHz packed 24-bit audio from eight
    // USB packets. One cycle per packet gives an 8 kHz tone.
    std::array<Byte, 48 * 6> packet{};
    for (unsigned i = 0; i < 48; ++i) {
        const auto x = std::int32_t(std::sin(2 * std::numbers::pi * i / 48) * 4194304.);
        hid::write(packet.data() + i * 6, x, 3);
        hid::write(packet.data() + i * 6 + 3, -x, 3);
    }
    uac::PcmDecoder decoder;
    PcmRing ring;
    for (unsigned i = 0; i < 8; ++i)
        assert(ring.write(decoder.unpack(packet, *find_rate(384000), 2)));
    StereoFrame block[max_block_frames]{};
    assert(ring.read(block) == max_block_frames);

    // Overflow the four-block queue during every spectrum frame, then
    // let the foreground catch up. The next frame must also make progress.
    const auto before = capture.drops();
    unsigned frames = 0;
    for (unsigned ms = 1; ms <= 120; ++ms) {
        capture.push(block, 1);
        engine.service(streams, ms);
        if (ms * spectrum_hz / 1000 != (ms - 1) * spectrum_hz / 1000) {
            for (unsigned i = 0; i < 5; ++i)
                capture.push(block, 1);
        }
        for (unsigned slice = 0; slice < 4; ++slice)
            engine.service(streams, ms);
        if (auto* low = streams.next()) {
            assert(low->at(0) == hid::spectrum_report_id && low->at(2) == 0);
            assert(low->at(3) & hid::levels_valid);
            const auto sequence = hid::read(low->data() + 8);
            streams.delivered();
            const auto* high = streams.next();
            assert(high && high->at(2) == 1 && hid::read(high->data() + 8) == sequence);
            assert(*std::max_element(high->payload(), high->payload() + 48) > 200);
            streams.delivered();
            ++frames;
        }
    }
    assert(frames == 7 && capture.drops() >= before + frames && engine.missed() == frames);
    // A late transform must keep its original timestamp across a deadline.
    for (unsigned ms = 121; ms <= 134; ++ms) {
        capture.push(block, 1);
        engine.service(streams, ms);
    }
    for (unsigned slice = 0; slice < 8; ++slice)
        engine.service(streams, 150);
    for (unsigned part = 0; part < 2; ++part) {
        const auto* report = streams.next();
        assert(report && report->at(2) == part && (report->at(3) & hid::levels_valid));
        assert(hid::read(report->data() + 12) == 134);
        streams.delivered();
    }
    streams.reset();
    capture.configure(0, 0, 3);
}
} // namespace

void test_analysis()
{
    test_led_reports();
    test_continuous_capture();
    test_spectrum_overflow();
    // Cold one-shot, no renewal. Allow bass history to warm up and ensure
    // that delivery releases ownership and leaves no residual capture.
    hid::Streams one;
    hid::Report request{16, 1, hid::once, 0, 3};
    request.put(0, 2, 2);
    auto ack = request.reply();
    assert(one.command(request, ack, 100, true, true) == hid::ok);
    Analyzer engine{};
    auto reset = engine.configure(one, 44100, 100);
    capture.configure(engine.active(), 0, reset);
    StereoFrame silence[44]{};
    for (unsigned ms = 101; ms < 1600 && one.owner(); ++ms) {
        capture.push(silence, 0);
        engine.service(one, ms);
        if (const auto* packet = one.next()) {
            assert(ms > 1100 && hid::read(packet->data() + 8) == hid::read(ack.payload() + 8));
            one.delivered();
        }
    }
    assert(!one.owner());
    reset = engine.configure(one, 44100, 1600);
    capture.configure(engine.active(), 0, reset);
    assert(!engine.active() && !capture.front());
    for (const auto& rate : rates) {
        const auto result = measure(rate.hz, 1000);
        auto it = std::ranges::max_element(result.spectrum);
        std::printf("%lu Hz tone 1k: bin %td level %d RMS %d peak %d\n", (unsigned long)rate.hz,
                    it - result.spectrum.begin(), *it, result.left, result.peak);
        assert(it - result.spectrum.begin() == 54 && *it >= 219 && *it <= 223);
        assert(result.left == 222 && result.right == 222 && result.peak == 228 && result.flags == 1);
    }
    for (auto rate : {352800u, 384000u}) {
        const auto whole = measure(rate, 1234, false, true, 3);
        const auto split = measure(rate, 1234, false, true, 3, true);
        assert(whole.spectrum == split.spectrum && whole.left == split.left && whole.peak == split.peak);
    }
    auto mono = measure(48000, 1000, true);
    assert(!mono.right && mono.left == 222 && mono.spectrum[54] >= 213 && mono.spectrum[54] <= 217);
    auto muted = measure(44100, 0);
    assert(!muted.left && !muted.right && muted.flags == 5);
    const auto bass = measure(48000, 20.75);
    const auto next = measure(48000, 22.4);
    const auto high = measure(384000, 19600);
    const auto kick = measure(384000, 100);
    assert(kick.onset_ms && kick.onset_ms <= 250);
    assert(high.onset_ms && high.onset_ms <= 17);
    assert(std::ranges::max_element(bass.spectrum) == bass.spectrum.begin());
    assert(std::ranges::max_element(next.spectrum) == next.spectrum.begin() + 1);
    assert(std::ranges::max_element(high.spectrum) == high.spectrum.end() - 1);
    auto bottom = measure(44100, 20);
    auto top = measure(352800, 20000);
    auto alias = measure(96000, 47000);
    std::printf("Edge levels %u %u, 47k alias into 1k %u\n", unsigned(bottom.spectrum[0]),
                unsigned(top.spectrum[95]), unsigned(alias.spectrum[54]));
    assert(bottom.spectrum[0] >= 200 && top.spectrum[95] >= 200 && alias.spectrum[54] < 110);
    auto pre = measure(48000, 100, false);
    auto post = measure(48000, 100, false, true, 3);
    assert(pre.left - post.left == 12 && std::abs(pre.spectrum[22] - post.spectrum[22] - 12) <= 1);
}
} // namespace mizunagi::tests
