#include "audio.hpp"
#include "controls.hpp"
#include "descriptors.hpp"
#include "playback.hpp"
#include "usb_vbus.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <vector>

using namespace mizunagi;

namespace {

void ring_test()
{
    PcmRing ring;
    std::array packet{StereoFrame{std::numeric_limits<std::int32_t>::min(), 0x12345679},
                      StereoFrame{17, -9}, StereoFrame{-1, 1}};
    std::array<StereoFrame, 4> output{};
    const auto data = std::as_bytes(std::span{packet});
    assert(!ring.write(data.first(7)));
    for (unsigned i = 0; i < 700; ++i) {
        assert(ring.write(data));
        assert(ring.read(output) == packet.size());
        assert(output[0].left == packet[0].left && output[0].right == packet[0].right);
        assert(output[2].left == -1 && output[2].right == 1);
        assert(output[3].left == 0 && output[3].right == 0);
    }
    for (unsigned i = 0; i < 682; ++i) {
        assert(ring.write(data));
    }
    assert(!ring.write(data));
    ring.reset();
    assert(ring.size() == 0 && ring.read(output) == 0);
}

void clock_test()
{
    for (const auto& rate : rates) {
        const auto pll = rate.family_441 ? 722534400u : 786432000u;
        assert(pll / (8u * rate.bit_clock_divider) == 64 * rate.hz);
        assert(rate.packet_bytes() <= 392);
        assert(find_rate(rate.hz) == &rate);
        Feedback feedback;
        feedback.reset(rate);
        std::uint32_t measured = 0;
        for (unsigned index = 0; index < 40000; ++index) {
            // A DAC ticking 500 ppm faster than the USB host.
            const auto frames = static_cast<unsigned>(std::uint64_t{index} * rate.hz * 10005 / 80000000);
            measured = feedback.sample((index + 16380) & 0x3fff, frames % (2 * rate.block_frames()),
                                       2 * rate.block_frames());
        }
        const double nominal = Feedback::nominal(rate.hz);
        assert(std::abs(measured / nominal - 1.0005) < 0.00011);
        assert(feedback.sample(8, 0, 2 * rate.block_frames()) > 0);
        feedback.reset(rate);
        assert(feedback.sample(1, 0, 0) == Feedback::nominal(rate.hz));
    }
    assert(Feedback::nominal(384000) == (48u << 16));
    assert(find_rate(32000) == nullptr);
}

void controls_test()
{
    Volume volume(40);
    assert(volume.usb_volume() == -60 * 256);
    assert(volume.usb_maximum() == -20 * 256);
    volume.set_usb_volume(-63 * 256);
    assert(volume.attenuation() == 126 && volume.startup_code() == 126);
    assert(volume.step(true) && volume.usb_volume() == -62 * 256);
    volume.set_usb_volume(0);
    assert(volume.attenuation() == 40 && !volume.step(true));
    volume.set_mute(true);
    assert(volume.muted());
    volume.set_mute(false);
    assert(!volume.muted() && volume.usb_volume() == -20 * 256);

    DebouncedButton button;
    assert(!button.pressed(true, 0xfffffff0));
    assert(!button.pressed(false, 0xfffffff5));
    assert(!button.pressed(true, 0xfffffffa));
    assert(!button.pressed(true, 13));
    assert(button.pressed(true, 14));
    assert(!button.pressed(true, 100));
    assert(!button.pressed(false, 102));
    assert(!button.pressed(false, 122));
    assert(!button.pressed(true, 123));
    assert(button.pressed(true, 143));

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

void jack_wrap_test()
{
    JackDetect jack;
    jack.edge(0xfffffff5u);
    assert(!jack.confirmed(true, 8));
    assert(jack.confirmed(true, 9));
    assert(jack.confirmed(true, 0x80000009u));
    assert(jack.confirmed(true, 8)); // After another wrap, insertion stays latched.
    jack.edge(10);
    assert(!jack.confirmed(false, 10));
    jack.edge(11);
    assert(!jack.confirmed(true, 30));
    assert(jack.confirmed(true, 31));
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

void stereo_peak_test()
{
    StereoPeak peak;
    assert(peak.sample(0xfffffff0, led_refresh_ms) == 0);
    constexpr std::array left{StereoFrame{-400, 0}};
    constexpr std::array right{StereoFrame{0, 600}};
    peak.add(std::as_bytes(std::span{left}));
    assert(peak.sample(17, led_refresh_ms) == 0);
    assert(peak.sample(18, led_refresh_ms) == 400);
    peak.add(std::as_bytes(std::span{right}));
    peak.add(std::as_bytes(std::span{left}));
    assert(peak.sample(52, led_refresh_ms) == 600);
    constexpr std::array opposite{StereoFrame{12345, -12345}};
    peak.add(std::as_bytes(std::span{opposite}));
    assert(peak.sample(86, led_refresh_ms) == 12345);
    constexpr std::array full{StereoFrame{std::numeric_limits<std::int32_t>::max(),
                                          std::numeric_limits<std::int32_t>::min()}};
    peak.add(std::as_bytes(std::span{full}));
    assert(peak.sample(120, led_refresh_ms) == 0x80000000u);
    assert(peak.sample(154, led_refresh_ms) == 0);
    peak.add(std::as_bytes(std::span{full}));
    peak.reset();
    assert(peak.sample(155, led_refresh_ms) == 0);
}

void volume_display_test()
{
    constexpr Rgb white{51, 51, 51}, red{51, 0, 0}, off{};
    LedDisplay display(55);
    assert(display.update(0, false, false, 119, false, 0) == LedFrame{});
    const auto start = display.update(100, true, false, 119, false, 0);
    assert(start.back() == white && start.front() == off);
    const auto end = display.update(550, true, true, 119, false, 0);
    assert(end.back() == off && end.front().red > 0);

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
    assert((frame.front() == Rgb{51, 51, 51} && frame.back() == off));
    display.update(6250, true, true, 115, false, full); // Interrupt the Volume intro.
    display.update(6500, true, false, 119, false, full); // Queue an overlay during the VU intro.
    display.update(7250, true, false, 119, false, full);
    assert((display.update(7450, true, false, 119, false, full)[0] == Rgb{51, 51, 51}));
    assert(display.update(7500, false, false, 119, false, full) == LedFrame{});
    assert(display.update(7800, true, false, 119, false, full)[0] == green);
}

void vbus_dip_test()
{
    assert(vbus_event(true, true, false) == VbusEvent::unchanged);
    assert(vbus_event(true, true, true) == VbusEvent::interrupted);
    assert(vbus_event(true, false, false) == VbusEvent::interrupted);
    assert(vbus_event(true, false, true) == VbusEvent::interrupted);
    assert(vbus_event(false, true, false) == VbusEvent::restored);
    assert(vbus_event(false, false, false) == VbusEvent::unchanged);
}

void descriptor_test()
{
    uac::Descriptors descriptors({0x1209, 1, 499});
    assert(descriptors.device[8] == 9 && descriptors.device[9] == 0x12);
    assert(descriptors.high_speed[8] == 250);
    for (const bool high_speed : {false, true}) {
        for (const bool other_speed : {false, true}) {
            const auto config = descriptors.configuration(high_speed, other_speed);
            assert(config.size() == uac::decode(config.subspan(2, 2)));
            assert(config[1] == (other_speed ? 7 : 2));
            unsigned endpoint_count = 0;
            bool exact_32_bit_slots = false;
            for (unsigned offset = 0; offset < config.size();) {
                const auto length = config[offset];
                assert(length >= 2 && offset + length <= config.size());
                const auto descriptor = config.subspan(offset, length);
                if (descriptor[1] == 5) {
                    ++endpoint_count;
                    if (descriptor[2] == uac::out_endpoint) {
                        assert(descriptor[3] == 5 && descriptor[6] == 1);
                        assert(uac::decode(descriptor.subspan(4, 2)) == 392);
                    }
                    if (descriptor[2] == uac::feedback_endpoint) {
                        assert(descriptor[3] == 0x11 && descriptor[4] == 4 && descriptor[6] == 4);
                    }
                }
                if (length == 6 && descriptor[1] == 0x24 && descriptor[2] == 2) {
                    exact_32_bit_slots = descriptor[3] == 1 && descriptor[4] == 4 && descriptor[5] == 32;
                }
                offset += length;
            }
            const bool audio = high_speed != other_speed;
            assert(endpoint_count == (audio ? 3u : 0u) && exact_32_bit_slots == audio);
        }
    }
    assert(uac::Descriptors::string(1, 0x409).size() == 18);
    assert(uac::Descriptors::string(1, 0x411).empty());

    std::array<std::uint8_t, 98> range{};
    assert(uac::clock_range(0xff, range) == 98);
    assert(uac::decode(std::span{range}.first(2)) == 8);
    for (unsigned i = 0; i < rates.size(); ++i) {
        const auto triplet = std::span{range}.subspan(2 + 12 * i, 12);
        assert(uac::decode(triplet.first(4)) == rates[i].hz);
        assert(uac::decode(triplet.subspan(4, 4)) == rates[i].hz);
        assert(uac::decode(triplet.last(4)) == 0);
    }
    assert(uac::clock_range(0x80, range) == 14);
    assert(uac::decode(std::span{range}.subspan(2, 4)) == 384000);
}

class FakeBoard final : public PlaybackHardware {
public:
    void output(Output signal, bool high) override
    {
        events.emplace_back(static_cast<unsigned>(signal) * 2 + high);
    }
    bool dac_identified() override { return identified; }
    bool configure_dac() override { return true; }
    bool mute(bool enabled) override { muted = enabled; return true; }
    bool bias_to_ground() override { ++bias_commands; return true; }
    bool attenuation(std::uint8_t code) override { last_attenuation = code; return true; }
    bool start_sai(const Rate& rate, std::uint32_t) override { running_rate = rate.hz; return true; }
    void stop_sai() override { running_rate = 0; }
    void silence() override {}
    bool locked() const override { return lock; }
    std::uint32_t lock_sequence() const override { return lock_edges; }
    bool data_ready() const override { return prefilled; }
    void amp_off() override { amp = false; }
    AmpEnable amp_on(std::uint32_t interlock, std::uint32_t qualified_lock) override
    {
        ++amp_attempts;
        if (interlock != amp_interlock) {
            return AmpEnable::request_changed;
        }
        assert(qualified_lock == lock_edges && lock);
        amp = true;
        if (flap_at_enable) {
            lock_edges += 2;
            amp_off();
            flap_at_enable = false;
            return AmpEnable::lock_changed;
        }
        return AmpEnable::enabled;
    }

    std::vector<unsigned> events;
    unsigned running_rate{}, bias_commands{}, lock_edges{}, last_attenuation{}, amp_attempts{}, amp_interlock{};
    bool amp{}, flap_at_enable{}, muted{true}, lock{true}, identified{true}, prefilled{true};
};

void playback_test()
{
    Volume volume(120);
    FakeBoard hw;
    Playback playback(hw, volume, true);
    PlaybackRequest request{find_rate(48000), 1, 0, 0, true};
    for (unsigned ms = 0; ms < 150; ++ms) {
        playback.service(ms, request);
        assert(!hw.amp);
    }
    assert((hw.events == std::vector<unsigned>{1, 3, 5, 7, 9}));
    assert(hw.running_rate == 48000 && hw.muted);
    playback.service(155, request);
    assert(hw.amp && hw.muted);
    volume.set_usb_volume(-80 * 256);
    playback.service(190, request);
    playback.service(191, request);
    assert(hw.amp && !hw.muted && hw.last_attenuation == 160);

    request.rate = find_rate(384000);
    ++request.session;
    playback.service(192, request);
    assert(!hw.amp && hw.muted && hw.running_rate == 48000);
    playback.service(197, request);
    assert(hw.running_rate == 384000 && hw.events.size() == 5);
    playback.service(198, request);
    ++hw.lock_edges;
    playback.service(207, request);
    playback.service(216, request);
    assert(!hw.amp);
    playback.service(217, request);
    assert(hw.amp);

    ++request.stop_sequence;
    playback.service(218, request);
    assert(!hw.amp && hw.muted);
    playback.service(223, request);
    assert(hw.bias_commands == 1 && hw.running_rate == 384000);
    playback.service(343, request);
    assert(hw.running_rate == 0);
    playback.service(348, request);
    assert((hw.events == std::vector<unsigned>{1, 3, 5, 7, 9, 8, 4, 2, 0, 6}));
    playback.service(447, request);
    assert(hw.events.size() == 10);
    playback.service(448, request);
    assert(hw.events.back() == 1);
    for (unsigned ms = 449; ms <= 639; ++ms) {
        playback.service(ms, request);
    }
    assert(hw.running_rate == 384000 && hw.amp && !hw.muted);
}

void late_pcm_test()
{
    Volume volume(120);
    FakeBoard hw;
    hw.prefilled = false;
    Playback playback(hw, volume, true);
    const PlaybackRequest request{find_rate(48000), 1, 0, 0, true};
    for (unsigned ms = 0; ms <= 400; ++ms) {
        playback.service(ms, request);
    }
    assert(hw.running_rate == 48000 && hw.muted && !hw.amp && hw.events.size() == 5);

    hw.lock = false;
    ++hw.lock_edges;
    playback.service(401, request);
    playback.service(639, request);
    hw.lock = true;
    ++hw.lock_edges;
    playback.service(640, request);
    playback.service(650, request);
    playback.service(660, request);
    assert(hw.running_rate == 48000 && hw.muted && !hw.amp && hw.events.size() == 5);

    // The elapsed bias guard stays retired past the signed timer comparison range.
    constexpr unsigned late = 0x80000300u;
    hw.prefilled = true;
    playback.service(late, request);
    assert(hw.amp && hw.muted);
    playback.service(late + 35, request);
    playback.service(late + 36, request);
    assert(hw.amp && !hw.muted && hw.events.size() == 5);
}

void amp_interlock_test()
{
    Volume volume(120);
    FakeBoard hw;
    hw.amp_interlock = 1;
    hw.flap_at_enable = true;
    Playback playback(hw, volume, true);
    PlaybackRequest request{find_rate(48000), 1, 0, 0, true};
    for (unsigned ms = 0; ms <= 155; ++ms) {
        playback.service(ms, request);
    }
    assert(hw.amp_attempts == 1 && !hw.amp); // Stale request rejected at enable.
    request.interlock = hw.amp_interlock;
    playback.service(156, request);
    assert(hw.amp_attempts == 2 && !hw.amp && hw.lock_edges == 2);
    for (unsigned ms = 157; ms < 167; ++ms) {
        playback.service(ms, request);
        assert(!hw.amp && hw.muted);
    }
    playback.service(167, request);
    assert(hw.amp_attempts == 3 && hw.amp && hw.muted);
    playback.service(202, request);
    playback.service(203, request);
    assert(hw.amp && !hw.muted && hw.events.size() == 5);
}

void cold_restart_wrap_test()
{
    Volume volume(120);
    FakeBoard hw;
    Playback playback(hw, volume, false);
    constexpr std::uint32_t start = 0xfffffe70u;
    const PlaybackRequest request{find_rate(48000), 1};
    for (unsigned ms = 0; ms < 220; ++ms) {
        playback.service(start + ms, request);
    }
    for (unsigned ms = 220; ms <= 350; ++ms) {
        playback.service(start + ms, {});
    }
    assert(hw.running_rate == 0 && hw.events.size() == 10);
    playback.service(start + 449, request);
    assert(hw.events.size() == 10);
    playback.service(start + 450, {});
    playback.service(start + 450 + 0x80000000u, request);
    assert(hw.events.size() == 11 && hw.events.back() == 1);
}

void fault_and_bench_test()
{
    Volume volume(160);
    FakeBoard hw;
    hw.identified = false;
    Playback playback(hw, volume, false);
    PlaybackRequest request{find_rate(48000), 1};
    for (unsigned ms = 0; ms < 300; ++ms) {
        playback.service(ms, request);
    }
    assert(!hw.amp && hw.running_rate == 0 && hw.events.size() == 10);
    hw.identified = true;
    ++request.session;
    for (unsigned ms = 300; ms < 550; ++ms) {
        playback.service(ms, request);
    }
    assert(!hw.amp && hw.running_rate == 48000 && !hw.muted && hw.last_attenuation == 160);
}

} // namespace

int main()
{
    ring_test();
    clock_test();
    descriptor_test();
    controls_test();
    jack_wrap_test();
    led_timing_test();
    led_retry_test();
    stereo_peak_test();
    volume_display_test();
    vu_display_test();
    vbus_dip_test();
    playback_test();
    late_pcm_test();
    amp_interlock_test();
    cold_restart_wrap_test();
    fault_and_bench_test();
}
