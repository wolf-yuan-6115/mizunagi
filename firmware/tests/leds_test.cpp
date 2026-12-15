#include "suites.hpp"

#include "controls.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>

namespace mizunagi::tests {
namespace {

void led_waveform_test()
{
    constexpr std::uint32_t pin = 1u << 15;
    std::array<std::uint32_t, led_words> waveform;
    const LedFrame pixels{{{51, 0, 0}, {0, 51, 0}, {0, 0, 51}, {7, 13, 23}}};
    encode_led_frame(waveform, pixels, pin);
    for (unsigned led = 0; led < led_count; ++led) {
        for (unsigned color = 0; color < 3; ++color) {
            unsigned byte = 0;
            for (unsigned bit = 0; bit < 8; ++bit) {
                const auto offset = (led * 24 + color * 8 + bit) * 5;
                assert(waveform[offset] == pin && waveform[offset + 2] == 0 && waveform[offset + 4] == 0);
                assert(waveform[offset + 1] + waveform[offset + 3] == pin);
                byte = 2 * byte + (waveform[offset + 3] == pin);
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
    assert(!frames.ready(57, white));
    frames.start(57, white);
    frames.finish(58, false);
    assert(!frames.ready(59, black, true));
    assert(frames.ready(60, black, true));
}

void volume_display_test()
{
    constexpr Rgb white{51, 51, 51}, red{51, 0, 0}, off{};
    constexpr Rgb pink{51, 22, 32}, mint{21, 51, 34};
    LedDisplay display(55);
    assert(display.update(0, false, false, 119, false, 0) == LedFrame{});
    const auto start = display.update(100, true, false, 119, false, 0);
    assert(start.back() == pink && start.front() == off);
    assert(display.update(290, true, false, 119, false, 0)[5] == mint);
    const auto end = display.update(528, true, true, 119, false, 0);
    assert(end.back() == off && end.front().blue == 50 && end.front().green > end.front().red);

    auto frame = display.update(800, true, false, 119, false, 0); // Step 34.
    assert(frame[0] == white && frame[6].red == 41 && frame[7] == off);
    display.update(810, true, false, 115, false, 0);
    frame = display.update(875, true, false, 115, false, 0);
    assert(frame[0].red == 51 && frame[0].green > 0 && frame[0].green < 51);
    frame = display.update(940, true, false, 115, false, 0); // Step 35.
    assert(frame[0] == red && frame[6] == red && frame[7] == off);
    display.update(950, true, false, 111, false, 0);
    frame = display.update(1080, true, false, 111, false, 0); // Step 36.
    assert((frame[6] == red && frame[7] == Rgb{10, 0, 0}));
    display.update(1090, true, false, 119, false, 0);
    frame = display.update(1155, true, false, 119, false, 0);
    assert(frame[0].green > 0 && frame[0].green < 51);
    assert(display.update(1220, true, false, 119, false, 0)[0] == white);
    display.update(1300, true, false, 119, true, 0);
    assert(display.update(1365, true, false, 119, true, 0)[0].red == 26);
    assert(display.update(1430, true, false, 119, true, 0) == LedFrame{});

    constexpr std::array brightness{0u, 10u, 20u, 31u, 41u, 51u};
    for (unsigned step = 0; step <= 50; ++step) {
        const auto attenuation = static_cast<std::uint8_t>(255 - 4 * step);
        const auto now = 1500u + 200 * step;
        display.update(now, true, false, attenuation, false, 0);
        const auto settled = display.update(now + 130, true, false, attenuation, false, 0);
        for (unsigned pixel = 0; pixel < led_count; ++pixel) {
            const auto level = std::clamp(static_cast<int>(step) - static_cast<int>(5 * pixel), 0, 5);
            const auto channel = brightness[level];
            assert(settled[pixel].red == channel);
            assert(settled[pixel].green == (step < 35 ? channel : 0));
            assert(settled[pixel].blue == settled[pixel].green);
        }
    }
}

void volume_intro_test()
{
    constexpr Rgb lavender{36, 21, 51}, white{51, 51, 51}, off{};
    LedDisplay display(120);
    display.update(0, true, false, 241, false, 0);
    display.update(800, true, true, 241, false, 0); // Enter VU mode.
    constexpr unsigned start = 1800;
    assert(display.update(start, true, true, 241, false, 0) == LedFrame{});
    assert((display.update(start + 270, true, false, 241, false, 0) ==
            LedFrame{lavender, lavender, lavender, lavender, lavender}));
    assert((display.update(start + 470, true, false, 241, false, 0) == LedFrame{lavender, lavender}));
    assert((display.update(start + 800, true, false, 241, false, 0) ==
            LedFrame{lavender, lavender, lavender, lavender, lavender, lavender, lavender, lavender}));
    const auto fading = display.update(start + 900, true, false, 241, false, 0);
    assert((fading.front() == Rgb{44, 36, 51} && fading[7] == Rgb{18, 11, 26} && fading[8] == off));
    assert(display.update(start + 1000, true, false, 241, false, 0) == LedFrame{white});
}

void vu_display_test()
{
    constexpr Rgb green{0, 51, 0}, yellow{51, 34, 0}, red{51, 0, 0}, off{};
    constexpr std::uint32_t full = 0x80000000u;
    LedDisplay display(55);
    display.update(0, true, false, 119, false, full);
    display.update(800, true, true, 119, false, full);
    auto frame = display.update(860, true, false, 119, false, full);
    assert(frame[4].blue == 51 && frame[5] == frame[4] && frame[0] == off);
    assert(display.update(1200, true, false, 119, false, full) == LedFrame{});
    assert(display.update(1260, true, false, 119, false, full) == frame);
    frame = display.update(1800, true, false, 119, false, full);
    assert(frame[5] == green && frame[6] == yellow && frame[8] == yellow && frame[9] == red);
    assert(display.update(1834, true, false, 119, false, 2147483) == LedFrame{});
    assert(display.update(1868, true, false, 119, false, 2147484)[0] == green);

    display.update(1900, true, false, 115, false, full);
    assert(display.update(1950, true, false, 115, false, full)[0].green == 26);
    assert(display.update(2000, true, false, 115, false, full) == LedFrame{});
    assert(display.update(2100, true, false, 115, false, full)[0] == red);
    display.update(2500, true, false, 111, false, full); // Extend the hold.
    assert(display.update(3999, true, false, 111, false, full)[0] == red);
    assert(display.update(4050, true, false, 111, false, full)[0].red == 26);
    const auto reversing = display.update(4050, true, false, 115, false, full);
    assert(reversing[0].red == 26);
    assert(display.update(4100, true, false, 115, false, full)[0] == red);
    assert(display.update(5650, true, false, 115, false, full) == LedFrame{});
    assert(display.update(5750, true, false, 115, false, full)[0] == green);

    display.update(5800, true, true, 115, false, full);
    frame = display.update(6200, true, false, 115, false, full);
    assert((frame.front() == Rgb{36, 21, 51} && frame.back() == off));
    display.update(6250, true, true, 115, false, full); // Interrupt the Volume intro.
    display.update(6500, true, false, 119, false, full); // Queue an overlay during the VU intro.
    display.update(7250, true, false, 119, false, full);
    assert((display.update(7450, true, false, 119, false, full)[0] == Rgb{51, 51, 51}));
    assert(display.update(7500, false, false, 119, false, full) == LedFrame{});
    assert(display.update(7800, true, false, 119, false, full)[0] == green);
}

} // namespace

void test_leds()
{
    led_waveform_test();
    led_timing_test();
    led_retry_test();
    volume_display_test();
    volume_intro_test();
    vu_display_test();
}

} // namespace mizunagi::tests
