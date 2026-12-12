#include "audio.hpp"
#include "controls.hpp"
#include "descriptors.hpp"
#include "playback.hpp"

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
    assert(volume.attenuation() == 40 && !volume.step(true) && volume.bar() == 10);
    volume.set_mute(true);
    assert(volume.bar() == 0);
    volume.set_mute(false);
    assert(volume.bar() == 10 && volume.usb_volume() == -20 * 256);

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
    encode_led_frame(waveform, 3, pin);
    for (unsigned led = 0; led < led_count; ++led) {
        for (unsigned color = 0; color < 3; ++color) {
            unsigned byte = 0;
            for (unsigned bit = 0; bit < 8; ++bit) {
                const auto offset = (led * 24 + color * 8 + bit) * 5;
                assert(waveform[offset] == pin && waveform[offset + 2] == 0 && waveform[offset + 4] == 0);
                assert(waveform[offset + 1] + waveform[offset + 3] == pin);
                byte = 2 * byte + (waveform[offset + 3] == pin);
            }
            assert(byte == (led < 3 ? 51u : 0u));
        }
    }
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
    bool data_ready() const override { return true; }
    void amp_off() override { amp = false; }
    bool amp_on(std::uint32_t) override { amp = true; return true; }

    std::vector<unsigned> events;
    unsigned running_rate{}, bias_commands{}, lock_edges{}, last_attenuation{};
    bool amp{}, muted{true}, lock{true}, identified{true};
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
    playback_test();
    fault_and_bench_test();
}
