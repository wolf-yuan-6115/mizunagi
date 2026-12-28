#include "audio/analysis.hpp"
#include "audio/equalizer.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace mizunagi::tests
{
using namespace analysis;
namespace
{
struct Result {
    std::array<Byte, 96> spectrum{};
    Byte left{}, right{}, peak{}, flags{};
    unsigned vu{}, frames{};
};

Result measure(unsigned hz, double tone, bool single = false, bool filter = false, Byte sources = 0)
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
    unsigned count = 0;
    for (unsigned ms = 1; ms <= 2000; ++ms) {
        unsigned size = ms * hz / 1000 - count;
        for (unsigned i = 0; i < size; ++i) {
            const auto x = std::int32_t(std::sin(2 * std::numbers::pi * tone * count++ / hz) * 1073741824.);
            samples[i] = {x, single ? 0 : -x};
        }
        auto block = std::span{samples}.first(size);
        capture.push(block, 0);
        if (filter)
            dsp.process(block);
        capture.push(block, 1);
        if (a.vu_due(ms))
            a.vu(streams, capture.take(), ms);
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
            }
            streams.delivered();
        }
    }
    assert(result.vu == 60 && result.frames == 60 && a.missed() == 0);
    streams.reset();
    reset = a.configure(streams, hz, 2001);
    capture.configure(a.active(), 0, reset);
    capture.push(samples, 0);
    assert(!capture.front() && !capture.take().samples && !a.vu_due(2100));
    return result;
}
} // namespace

void test_analysis()
{
    for (const auto& rate : rates) {
        const auto result = measure(rate.hz, 1000);
        auto it = std::ranges::max_element(result.spectrum);
        std::printf("%lu Hz tone 1k: bin %td level %d RMS %d peak %d\n", (unsigned long)rate.hz,
                    it - result.spectrum.begin(), *it, result.left, result.peak);
        assert(it - result.spectrum.begin() == 54 && *it >= 219 && *it <= 223);
        assert(result.left == 222 && result.right == 222 && result.peak == 228 && result.flags == 1);
    }
    auto mono = measure(48000, 1000, true);
    assert(!mono.right && mono.left == 222 && mono.spectrum[54] >= 213 && mono.spectrum[54] <= 217);
    auto muted = measure(44100, 0);
    assert(!muted.left && !muted.right && muted.flags == 5);
    const auto bass = measure(48000, 20.75);
    const auto next = measure(48000, 22.4);
    const auto high = measure(384000, 19600);
    assert(std::ranges::max_element(bass.spectrum) == bass.spectrum.begin());
    assert(std::ranges::max_element(next.spectrum) == next.spectrum.begin() + 1);
    assert(std::ranges::max_element(high.spectrum) == high.spectrum.end() - 1);
    auto pre = measure(48000, 100, false);
    auto post = measure(48000, 100, false, true, 3);
    assert(pre.left - post.left == 12 && std::abs(pre.spectrum[22] - post.spectrum[22] - 12) <= 1);
}
} // namespace mizunagi::tests
