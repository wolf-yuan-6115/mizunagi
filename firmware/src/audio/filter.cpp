#include "equalizer.hpp"
#include <cmath>

namespace mizunagi::eq {
void Processor::process(std::span<StereoFrame> block)
{
    if (block.empty())
        return;
    const auto phase = transition_.load(std::memory_order_acquire);
    auto& bank = banks_[active_];
    if (phase == idle && !bank.count && bank.scale == 1)
        return;
    unsigned n = 0;
    for (const auto& f : block)
        scratch_[n++] = {f.left * bank.scale, f.right * bank.scale};
    // Iterate over the block section by section to keep both channels'
    // histories and all coefficients in registers.
    for (unsigned j = 0; j < bank.count; ++j) {
        auto& section = bank.filters[j];
        State l = section.l, r = section.r;
        auto step = [&](float x, State& s) {
            const float v = x - s.low;
            const float b = section.a1 * s.band + section.a2 * v;
            const float y = s.low + section.a2 * s.band + section.a3 * v;
            s.band = 2 * b - s.band;
            s.low = 2 * y - s.low;
            return section.m0 * x + section.m1 * b + section.m2 * y;
        };
        for (unsigned i = 0; i < n; ++i) {
            scratch_[i].l = step(scratch_[i].l, l);
            scratch_[i].r = step(scratch_[i].r, r);
        }
        section.l = l;
        section.r = r;
    }
    Word clipped[2]{};
    bool fault = false;
    auto sample = [&](float x, unsigned channel) -> std::int32_t {
        if (!std::isfinite(x)) {
            fault = true;
            return 0;
        }
        if (x >= 2147483648.f) {
            ++clipped[channel];
            return INT32_MAX;
        }
        if (x < -2147483648.f) {
            ++clipped[channel];
            return INT32_MIN;
        }
        return static_cast<std::int32_t>(x);
    };
    const float increment = 1.f / n;
    for (unsigned i = 0; i < n; ++i) {
        float a = phase == fade_out ? (n - 1 - i) * increment : phase == fade_in ? (i + 1) * increment : 1.f;
        block[i] = {sample(scratch_[i].l * a, 0), sample(scratch_[i].r * a, 1)};
    }
    if (fault) {
        std::ranges::fill(block, StereoFrame{});
        for (auto& f : bank.filters)
            f.l = f.r = {};
        faults_.fetch_add(1, std::memory_order_relaxed);
    }
    for (unsigned c = 0; c < 2; ++c)
        if (clipped[c])
            clips_[c].fetch_add(clipped[c], std::memory_order_relaxed);
    if (phase == fade_out) {
        active_ ^= 1;
        transition_.store(fade_in, std::memory_order_release);
    } else if (phase == fade_in) {
        transition_.store(idle, std::memory_order_release);
    }
}
} // namespace mizunagi::eq
