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

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace mizunagi::tests {
namespace {

using DisplayLink::streaming;
using DisplayButton::none;
using DisplayButton::mode;

constexpr Rgb jade{0, 51, 22}, blue{0, 13, 51}, hot_pink{51, 0, 26};
constexpr LedFrame aurora{jade, jade, jade, jade, jade, blue, blue, blue, hot_pink, hot_pink};

void led_waveform_test()
{
    LedWaveform waveform{};
    const LedFrame pixels{{{51, 0, 0}, {0, 51, 0}, {0, 0, 51}, {7, 13, 23}, {255, 128, 170}}};
    encode_led_frame(waveform, pixels);
    for (unsigned led = 0; led < led_count; ++led) {
        for (unsigned color = 0; color < 3; ++color) {
            unsigned byte = 0;
            for (unsigned bit = 0; bit < 8; ++bit) {
                const auto offset = (led * 24 + color * 8 + bit) * 2;
                const auto pulse = waveform[offset], space = waveform[offset + 1];
                assert(pulse.data == 0 && space.data == 0);
                assert((pulse.command & ~0xfffu) == 0x01080000u); // PCS1, RX masked
                assert((space.command & ~0xfffu) == 0x00080000u); // PCS0, RX masked
                // Count the root clocks from PCS assertion to deassertion,
                // including setup, hold and the last half SCK period.
                const auto clocks = [](unsigned command) {
                    return led_pcs_setup + ((command & 0xfff) + 1) * led_sck_divider
                           - led_sck_divider / 2 + led_pcs_hold;
                };
                const auto high = clocks(pulse.command), low = clocks(space.command);
                assert(high == 34 || high == 94);
                // 132 clocks at 105.6 MHz give 1.25 us per bit in every display mode.
                assert(high + low + 2 * led_spi_gap == 132);
                byte = 2 * byte + (high == 94);
            }
            const auto pixel = pixels[led];
            const std::array grb{pixel.green, pixel.red, pixel.blue};
            assert(byte == grb[color]);
        }
    }
}

void led_timing_test()
{
    constexpr LedFrame white{{{51, 51, 51}}}, red{{{51, 0, 0}}}, black{};
    LedFrames frames;
    assert(frames.ready(0xfffffffdu, white));
    frames.start(0xfffffffdu, white);
    assert(!frames.timed_out(0xffffffffu));
    assert(frames.timed_out(0));
    // DMA completed before a tick and the line was driven idle just after it.
    frames.finish(0xffffffffu, true);
    assert(!frames.ready(0xffffffffu, black, true));
    assert(!frames.ready(0, black, true));
    assert(frames.ready(1, black, true));
    assert(!frames.ready(1, red));
    assert(!frames.ready(30, red));
    assert(!frames.ready(31, white)); // Retire refresh while the content stays the same.
    assert(frames.ready(0x8000001fu, red));
    assert(frames.ready(30, red)); // Both guards stay retired after another wrap.
}

void led_refresh_mode_test()
{
    LedDisplay display(0);
    const auto timing = [&](unsigned now, DisplayLink link = streaming, DisplayButton button = none,
                            bool muted = false, std::uint8_t attenuation = 19) {
        display.update(now, link, button, attenuation, muted, 0x80000000u);
        return display.timing();
    };

    assert(timing(0) == LedTiming::normal); // Boot sweep
    assert(timing(700) == LedTiming::vu);
    assert(timing(800, streaming, none, true) == LedTiming::normal);
    assert(timing(900) == LedTiming::vu);
    timing(1000, streaming, DisplayButton::volume, false, 17);
    assert(timing(1200, streaming, none, false, 17) == LedTiming::normal); // Volume overlay
    assert(timing(2700, streaming, none, false, 17) == LedTiming::vu);
    assert(timing(2800, streaming, mode) == LedTiming::normal);
    assert(timing(3800) == LedTiming::normal); // Volume mode
    assert(timing(3900, streaming, mode) == LedTiming::normal); // VU intro
    assert(timing(4900) == LedTiming::vu);
    assert(timing(5000, DisplayLink::idle) == LedTiming::normal);
    assert(timing(5100) == LedTiming::vu);
    assert(timing(5200, DisplayLink::off) == LedTiming::normal);
}

void led_retry_test()
{
    constexpr LedFrame white{{{51, 51, 51}}}, black{};
    LedFrames frames;
    frames.start(0xfffffff0u, white);
    frames.finish(0xfffffff1u, true);
    assert(frames.ready(0xfffffff3u, black, true));
    frames.start(0xfffffff3u, black);
    frames.finish(0xfffffff4u, false);
    assert(!frames.ready(21, black, true));
    assert(!frames.ready(21, white));
    assert(frames.ready(22, white)); // Restore the latest frame even if it matched the old display.
    frames.start(22, white);
    frames.finish(23, true);
    assert(!frames.ready(56, white));
    frames.start(56, white);
    frames.finish(57, false);
    assert(!frames.ready(58, black, true));
    assert(frames.ready(59, black, true));
}

void default_display_test()
{
    constexpr Rgb pink{51, 22, 32}, mint{21, 51, 34}, off{};
    LedDisplay display(0);
    assert(display.update(0, DisplayLink::off, none, 19, false, 0) == LedFrame{});
    const auto start = display.update(100, streaming, none, 19, false, 0);
    assert(start.back() == pink && start.front() == off);
    assert(display.update(290, streaming, none, 19, false, 0)[5] == mint);
    const auto end = display.update(528, streaming, none, 19, false, 0);
    assert(end.back() == off && end.front().blue == 50 && end.front().green > end.front().red);

    // The sweep fades straight into the live meter, even with the volume set to 69%.
    constexpr std::uint32_t full = 0x80000000u;
    assert((display.update(735, streaming, none, 19, false, full).back() == Rgb{26, 0, 13}));
    assert(display.update(800, streaming, none, 19, false, full) == aurora);
    assert(display.update(817, streaming, none, 19, false, 0) == LedFrame{});
}

void volume_display_test()
{
    constexpr Rgb green{0, 51, 0}, red{51, 0, 0}, off{};
    LedDisplay display(0);
    display.update(0, streaming, mode, 19, false, 0);
    auto frame = display.update(1000, streaming, none, 19, false, 0); // 69%
    assert(frame[0] == green && frame[6].green == 46 && frame[7] == off);
    display.update(1010, streaming, none, 18, false, 0);
    frame = display.update(1075, streaming, none, 18, false, 0);
    assert((frame[0] == Rgb{26, 26, 0}));
    frame = display.update(1140, streaming, none, 18, false, 0); // 71%
    assert((frame[0] == red && frame[6] == red && frame[7] == Rgb{5, 0, 0}));

    // The host uses a cubic scale. Check the observed Linux level and common slider positions.
    constexpr std::array cases{
        std::pair{255, 1}, std::pair{156, 5}, std::pair{140, 7}, std::pair{120, 10},
        std::pair{60, 32}, std::pair{36, 50}, std::pair{19, 69}, std::pair{18, 71}, std::pair{0, 100},
    };
    unsigned now = 1300;
    for (const auto [attenuation, percent] : cases) {
        display.update(now, streaming, none, attenuation, false, 0);
        const auto settled = display.update(now + 130, streaming, none, attenuation, false, 0);
        for (unsigned pixel = 0; pixel < led_count; ++pixel) {
            const auto level = std::clamp(percent - static_cast<int>(10 * pixel), 0, 10);
            const auto channel = (51 * level + 5) / 10;
            assert(settled[pixel].red == (percent >= 70 ? channel : 0));
            assert(settled[pixel].green == (percent < 70 ? channel : 0));
            assert(settled[pixel].blue == 0);
        }
        now += 200;
    }
    LedDisplay limited(120);
    limited.update(0, streaming, mode, 0, false, 0);
    assert(limited.update(1000, streaming, none, 0, false, 0) == LedFrame{green});
}

void volume_intro_test()
{
    constexpr Rgb lavender{36, 21, 51}, green{0, 51, 0}, off{};
    LedDisplay display(120);
    display.update(0, streaming, none, 120, false, 0);
    constexpr unsigned start = 800;
    assert(display.update(start, streaming, mode, 120, false, 0) == LedFrame{});
    assert((display.update(start + 270, streaming, none, 120, false, 0) ==
            LedFrame{lavender, lavender, lavender, lavender, lavender}));
    assert((display.update(start + 470, streaming, none, 120, false, 0) == LedFrame{lavender, lavender}));
    assert((display.update(start + 800, streaming, none, 120, false, 0) ==
            LedFrame{lavender, lavender, lavender, lavender, lavender, lavender, lavender, lavender}));
    const auto fading = display.update(start + 900, streaming, none, 120, false, 0);
    assert((fading.front() == Rgb{18, 36, 26} && fading[7] == Rgb{18, 11, 26} && fading[8] == off));
    assert(display.update(start + 1000, streaming, none, 120, false, 0) == LedFrame{green});
}

void vu_response_test()
{
    LedDisplay display(0);
    LedFrames frames;
    display.update(0, streaming, none, 19, false, 0);
    StereoPeak peak;
    constexpr std::array loud{StereoFrame{std::numeric_limits<std::int32_t>::min(), 0}};
    constexpr unsigned start = 700;
    peak.sample_at_hz(start, vu_refresh_hz);
    const auto initial = display.update(start, streaming, none, 19, false, 0);
    frames.start(start, initial, display.timing());
    frames.finish(start + 1, true);
    unsigned sent = 0;
    for (unsigned ms = 1; ms <= 1000; ++ms) {
        const unsigned now = start + ms;
        if (((ms - 1) * 120 / 1000) % 2 == 0) {
            peak.add(std::as_bytes(std::span{loud}));
        }
        const auto level = peak.sample_at_hz(now, vu_refresh_hz);
        const auto frame = display.update(now, streaming, none, 19, false, level);
        const auto expected = ms * 120 / 1000;
        assert(frame == (expected % 2 ? aurora : LedFrame{}));
        if (frames.ready(now, frame)) {
            frames.start(now, frame, display.timing());
            frames.finish(now + 1, true);
            ++sent;
        }
        assert(sent == expected);
    }
    assert(sent == 120);
}

void vu_display_test()
{
    constexpr Rgb green{0, 51, 0}, red{51, 0, 0}, off{};
    constexpr std::uint32_t full = 0x80000000u;
    LedDisplay display(0);
    display.update(0, streaming, mode, 19, false, full);
    display.update(800, streaming, mode, 19, false, full);
    auto frame = display.update(860, streaming, none, 19, false, full);
    assert(frame[4].blue == 51 && frame[5] == frame[4] && frame[0] == off);
    assert(display.update(1200, streaming, none, 19, false, full) == LedFrame{});
    assert(display.update(1260, streaming, none, 19, false, full) == frame);
    frame = display.update(1800, streaming, none, 19, false, full);
    assert(frame == aurora);
    LedDisplay steady(0);
    steady.update(0, streaming, none, 19, false, 0);
    assert(steady.update(700, streaming, none, 19, false, 2147484) == LedFrame{jade});
    assert(steady.update(1000, streaming, none, 19, false, 0x10000000u) ==
           (LedFrame{jade, jade, jade, jade, jade})); // 1/8 amplitude is 50%.
    frame = steady.update(1300, streaming, none, 19, false, 0x40000000u);
    assert((frame[6] == blue && frame[7] == Rgb{0, 12, 46} && frame[8] == off)); // 79%
    display.update(1900, streaming, none, 18, false, full);
    assert((display.update(1950, streaming, none, 18, false, full)[0] == Rgb{0, 26, 11}));
    assert(display.update(2000, streaming, none, 18, false, full) == LedFrame{});
    assert(display.update(2100, streaming, none, 18, false, full)[0] == red);
    display.update(2500, streaming, none, 15, false, full); // Extend the hold.
    assert(display.update(3999, streaming, none, 15, false, full)[0] == red);
    assert(display.update(4050, streaming, none, 15, false, full)[0].red == 26);
    const auto reversing = display.update(4050, streaming, none, 18, false, full);
    assert(reversing[0].red == 26);
    assert(display.update(4100, streaming, none, 18, false, full)[0] == red);
    assert(display.update(5650, streaming, none, 18, false, full) == LedFrame{});
    assert(display.update(5750, streaming, none, 18, false, full)[0] == jade);

    display.update(5800, streaming, mode, 18, false, full);
    frame = display.update(6200, streaming, none, 18, false, full);
    assert((frame.front() == Rgb{36, 21, 51} && frame.back() == off));
    display.update(6250, streaming, mode, 18, false, full); // Interrupt the Volume intro.
    display.update(6500, streaming, none, 19, false, full); // Queue an overlay during the VU intro.
    display.update(7250, streaming, none, 19, false, full);
    assert(display.update(7450, streaming, none, 19, false, full)[0] == green);
    assert(display.update(7500, DisplayLink::off, none, 19, false, full) == LedFrame{});
    assert(display.update(7800, streaming, none, 19, false, full).back().red == 51);
    assert(display.update(8500, streaming, none, 19, false, full).front() == jade);
}

constexpr LedFrame bar_at_71_percent(Rgb full, Rgb partial)
{
    return {full, full, full, full, full, full, full, partial};
}

constexpr auto red_bar = bar_at_71_percent({51, 0, 0}, {5, 0, 0});
constexpr auto white_bar = bar_at_71_percent({51, 51, 51}, {5, 5, 5});

void muted_display_test()
{
    using DisplayLink::idle;
    using DisplayButton::volume;
    constexpr Rgb half_green{0, 26, 0}, green{0, 51, 0};
    constexpr auto green_bar = bar_at_71_percent(green, {0, 5, 0});
    constexpr LedFrame black{};
    constexpr std::uint32_t peak = 2147484;
    LedDisplay display(0);
    const auto update = [&](unsigned now, DisplayLink link = streaming, DisplayButton button = none,
                            bool muted = true) {
        return display.update(now, link, button, 18, muted, peak);
    };

    update(0, streaming, mode, false);
    assert(update(1000, streaming, none, false) == red_bar);
    assert(update(1000) == black);
    assert(update(1100).front() == half_green);
    assert(update(1200) == green_bar && update(1600) == green_bar);
    assert(update(1700).front() == half_green);
    assert(update(1800) == black && update(2500) == black);
    assert(update(2700) == green_bar);
    assert(update(3050, streaming, mode) == black); // Switch to VU while muted.
    assert(update(3110)[4].blue == 51);
    assert(update(4200) == green_bar);
    assert(update(122700) == green_bar); // Streaming mute has no two-minute timeout.
    assert(update(122701, streaming, none, false) == LedFrame{jade});

    display.update(123000, streaming, none, 19, false, peak);
    assert(display.update(123200, streaming, none, 19, false, peak)[6].green == 46); // Live VU overlay.
    assert(update(123300) == black);
    assert(update(123500) == green_bar);
    assert(update(123501, streaming, none, false) == LedFrame{jade}); // Muting discarded the overlay.

    assert(update(124000, idle) == black);
    assert(update(124200, idle) == white_bar);
    assert(update(124500, idle, volume) == red_bar);
    assert(update(129499, idle) == red_bar);
    assert(update(129500, idle) == black);
    assert(update(130200, idle) == white_bar);
    assert(update(130201) == black); // Reopen while still muted and start a new green pulse.
    assert(update(130401) == green_bar);
    assert(update(130402, streaming, none, false) == LedFrame{jade});
}

void audio_idle_display_test()
{
    using DisplayLink::idle;
    using DisplayButton::volume;
    constexpr Rgb cyan{0, 51, 51}, green{0, 51, 0};
    constexpr LedFrame black{};
    constexpr LedFrame vu{jade};
    constexpr std::uint32_t peak = 2147484;
    LedDisplay display(0);
    constexpr std::uint32_t entered = 0xfffffff0u;
    const auto update = [&](unsigned elapsed, DisplayLink link = idle, DisplayButton button = none) {
        return display.update(entered + elapsed, link, button, 18, false, peak);
    };

    display.update(entered - 2200, streaming, none, 18, false, peak);
    assert(display.update(entered - 1, streaming, none, 18, false, peak) == vu);
    constexpr auto half_bar = bar_at_71_percent({26, 26, 26}, {3, 3, 3});
    constexpr auto dim_bar = bar_at_71_percent({31, 31, 31}, {3, 3, 3});
    constexpr auto dim_half_bar = bar_at_71_percent({16, 16, 16}, {2, 2, 2});
    assert(update(0) == black);
    assert(update(100) == half_bar);
    assert(update(200) == white_bar && update(600) == white_bar);
    assert(update(700) == half_bar);
    assert(update(800) == black && update(1500) == black);
    assert(update(1600) == half_bar && update(1700) == white_bar);
    assert(update(2100, streaming) == vu);

    constexpr unsigned closed_again = 3000;
    assert(update(closed_again) == black && update(closed_again + 200) == white_bar);
    assert(update(closed_again + 59100) == white_bar);
    assert(update(closed_again + 60100) == dim_half_bar);
    assert(update(closed_again + 60200) == dim_bar);
    assert(update(closed_again + 119100) == dim_bar);
    assert(update(closed_again + 119200) == dim_half_bar);
    assert(update(closed_again + 119300) == black);
    assert(update(closed_again + 120000) == black);
    assert(update(closed_again + 121700) == black);
    assert(update(closed_again + 122001, idle, mode) == black);
    assert(update(closed_again + 123001) == red_bar); // VU to Volume while the sink is closed.
    assert(update(closed_again + 123002, streaming) == red_bar);

    assert(update(127000) == black && update(127200) == white_bar);
    assert(update(127400, idle, mode) == black);
    assert(update(127460)[4] == cyan); // Volume to VU while the sink is closed.
    assert(update(127500, streaming) == vu); // Reopen during the intro.

    assert(update(128000) == black && update(128200) == white_bar);
    assert(update(128500, idle, volume) == red_bar);
    assert(update(128700) == red_bar); // Waking the VU display shows the stored volume.
    assert(update(128701, streaming) == vu);
    assert(update(129000) == black && update(129200) == white_bar);
    display.update(entered + 129500, idle, volume, 120, false, 0);
    assert(display.update(entered + 129700, idle, none, 120, false, 0).front() == green);
    assert(display.update(entered + 134498, idle, none, 120, false, 0).front() == green);
    update(134499, idle, volume); // Extend the wake just before it expires.
    assert(update(139498) == red_bar);
    assert(update(139499) == black);
    assert(update(139700) == white_bar); // Return to the original blink phase.
    assert(update(139701, streaming) == vu);
}

void display_brightness_test()
{
    using DisplayLink::idle;
    using DisplayLink::off;
    using DisplayButton::volume;
    constexpr Rgb green{0, 51, 0}, dim_green{0, 31, 0}, dim_jade{0, 31, 13};
    constexpr LedFrame black{}, white{{{51, 51, 51}}}, dim_white{{{31, 31, 31}}};
    constexpr LedFrame green_bar{green}, dim_green_bar{dim_green};
    constexpr std::uint32_t peak = 2147484;
    constexpr std::uint32_t start = 0xfffffff0u;
    LedDisplay display(120);
    const auto update = [&](unsigned elapsed, DisplayButton button = none, std::uint8_t attenuation = 120,
                            bool muted = false) {
        return display.update(start + elapsed, streaming, button, attenuation, muted, 0);
    };

    update(0, mode);
    assert(update(179999) == green_bar && update(180000) == dim_green_bar);
    assert(update(180001, volume) == green_bar); // A press restores brightness even at a volume limit.
    assert(update(360000) == green_bar && update(360001) == dim_green_bar);
    assert(update(360002, none, 119) == green_bar); // Host changes can leave the bar length identical.
    assert(update(540002, none, 119) == dim_green_bar);
    assert(update(540003, none, 119, true) == black);
    assert(update(540203, none, 119, true) == green_bar);
    assert(update(720203, none, 119, true) == dim_green_bar);
    assert(update(720204, none, 119) == green_bar);

    display.update(start + 900134, streaming, mode, 119, false, peak);
    assert(display.update(start + 901134, streaming, none, 119, false, peak).front() == jade);
    const auto dim = display.update(start + 1080134, streaming, none, 119, false, 0x80000000u);
    assert((dim[0] == dim_jade && dim[6] == Rgb{0, 8, 31} && dim[9] == Rgb{31, 0, 16})); // Audio peaks do not restart inactivity.
    assert(display.update(start + 1080135, streaming, none, 119, false, 0x80000000u, true)[6] == blue);

    constexpr unsigned close = 1300000;
    assert(display.update(start + close, idle, none, 119, false, 0) == black);
    assert(display.update(start + close + 200, idle, none, 119, false, 0) == white);
    assert(display.update(start + close + 60200, idle, none, 119, false, 0) == dim_white);
    assert(display.update(start + close + 60201, idle, none, 119, false, 0, true) == white);
    assert(display.update(start + close + 61700, idle, none, 119, false, 0) == white);
    assert(display.update(start + close + 120000, idle, none, 119, false, 0, true) == black);
    assert(display.update(start + close + 120001, streaming, none, 119, false, peak).front() == jade);
    assert(display.update(start + close + 300001, streaming, none, 119, false, peak).front() == dim_jade);
    assert(display.update(start + close + 300002, off, mode, 119, false, peak, true) == black);
    assert((display.update(start + close + 300003, streaming, none, 119, false, peak).back() == Rgb{51, 22, 32}));
}

void usb_suspend_display_test()
{
    using DisplayLink::idle;
    using DisplayLink::off;
    using DisplayButton::volume;
    constexpr Rgb pink{51, 22, 32}, white{51, 51, 51};
    constexpr std::uint32_t peak = 2147484;
    constexpr LedFrame black{}, vu{jade};
    LedDisplay display(120);
    display.update(0, streaming, none, 120, false, peak);
    assert(display.update(1800, streaming, none, 120, false, peak) == vu);
    assert(display.update(2000, idle, none, 120, false, 0) == black);
    assert(display.update(2130, idle, none, 120, false, 0) != black);
    assert(display.update(2131, off, none, 120, false, 0) == black);
    assert(display.update(4010, off, mode, 120, false, 0) == black);
    assert(display.update(6010, off, volume, 120, false, 0) == black);
    assert(display.update(124000, off, none, 120, false, 0) == black);
    assert(display.update(124001, streaming, none, 120, false, peak).back() == pink);
    assert(display.update(124701, streaming, none, 120, false, peak) == vu);

    assert(display.update(125000, idle, none, 120, false, 0) == black);
    assert(display.update(245000, idle, none, 120, false, 0) == black);
    assert(display.update(245001, off, none, 120, false, 0) == black);
    assert(display.update(246000, idle, none, 120, false, 0).back() == pink);
    assert(display.update(247700, idle, none, 120, false, 0) == LedFrame{white});
    assert(display.update(366000, idle, none, 120, false, 0) == black);
}

void mode_interrupts_animation_test()
{
    constexpr Rgb pink{51, 22, 32}, cyan{0, 51, 51}, lavender{36, 21, 51}, green{0, 51, 0};
    constexpr std::uint32_t peak = 0x80000000u;
    constexpr LedFrame black{};
    LedDisplay display(0);
    display.update(0, streaming, mode, 120, false, peak);
    display.update(800, DisplayLink::off, none, 120, false, peak);
    const auto update = [&](unsigned now, DisplayButton button = none) {
        return display.update(now, streaming, button, 120, false, peak);
    };

    assert(update(1000).back() == pink);
    assert(update(1100, mode) == black); // Volume to VU interrupts the resume sweep.
    assert(update(1160)[4] == cyan);
    assert(update(1180, mode) == black); // VU to Volume interrupts the VU intro.
    assert(update(1450).front() == lavender);
    assert(update(1470, mode) == black); // The latest press selects VU.
    assert(update(1530)[4] == cyan);
    const auto frame = update(2470);
    assert(frame == aurora);

    display.update(2500, streaming, none, 84, false, peak);
    assert((display.update(2700, streaming, none, 84, false, peak) == LedFrame{green, green}));
    assert(display.update(2720, streaming, mode, 84, false, peak) == black);
    assert(display.update(2990, streaming, none, 84, false, peak).front() == lavender);
}

} // namespace

void test_leds()
{
    led_waveform_test();
    led_timing_test();
    led_refresh_mode_test();
    led_retry_test();
    default_display_test();
    volume_display_test();
    volume_intro_test();
    vu_response_test();
    vu_display_test();
    muted_display_test();
    audio_idle_display_test();
    display_brightness_test();
    usb_suspend_display_test();
    mode_interrupts_animation_test();
}

} // namespace mizunagi::tests
