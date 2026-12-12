#include "audio.hpp"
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
    bool attenuation(std::uint8_t) override { return true; }
    bool start_sai(const Rate& rate, std::uint32_t) override { running_rate = rate.hz; return true; }
    void stop_sai() override { running_rate = 0; }
    void silence() override {}
    bool locked() const override { return lock; }
    std::uint32_t lock_sequence() const override { return lock_edges; }
    bool data_ready() const override { return true; }
    void amp_off() override { amp = false; }
    bool amp_on(std::uint32_t) override { amp = true; return true; }

    std::vector<unsigned> events;
    unsigned running_rate{}, bias_commands{}, lock_edges{};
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
    playback.service(190, request);
    playback.service(191, request);
    assert(hw.amp && !hw.muted);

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
    Volume volume(120);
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
    assert(!hw.amp && hw.running_rate == 48000 && !hw.muted);
}

} // namespace

int main()
{
    ring_test();
    clock_test();
    playback_test();
    fault_and_bench_test();
}
