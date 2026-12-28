#include "analysis.hpp"
#include <cmath>

namespace mizunagi::analysis {
Analyzer analyzer;
namespace {
constexpr unsigned n = 256, octaves = 9;
constexpr float pi = 3.14159265359f;
struct Pair {
    float l, r;
};
__attribute__((section(".dma"))) Pair history[octaves][n];
Pair scratch[n], rotation[n / 2];
float window[n];
unsigned positions[octaves], first;
struct Range {
    Byte octave, begin, end;
} ranges[spectrum_bands];

// Symmetric half-band FIR. Even offsets except the centre vanish. The last
// conversion into the 44.1/48 kHz octave has the narrowest transition.
template <unsigned centre> struct HalfBand {
    float coefficients[(centre + 1) / 2];
    void initialize()
    {
        float sum = 0;
        for (unsigned i = 1; i <= centre; i += 2) {
            float angle = pi * i / centre;
            float v = (i & 2 ? -1.f : 1.f) * (.42f + .5f * std::cos(angle) + .08f * std::cos(2 * angle)) / i;
            coefficients[i / 2] = v;
            sum += v;
        }
        for (auto& v : coefficients)
            v *= .25f / sum;
    }
    template <unsigned length> bool step(Pair (&ring)[length], unsigned& index, Pair& x) const
    {
        static_assert(length > 2 * centre && !(length & (length - 1)));
        const auto current = index++;
        ring[current & (length - 1)] = x;
        if (!(current & 1))
            return false;
        const unsigned mid = current - centre;
        auto y = ring[mid & (length - 1)];
        y.l *= .5f;
        y.r *= .5f;
        for (unsigned i = 1; i <= centre; i += 2) {
            const auto a = ring[(mid - i) & (length - 1)], b = ring[(mid + i) & (length - 1)];
            y.l += (a.l + b.l) * coefficients[i / 2];
            y.r += (a.r + b.r) * coefficients[i / 2];
        }
        x = y;
        return true;
    }
};
HalfBand<15> narrow;
HalfBand<47> wide;
Pair regular[11][32], final_stage[128];
unsigned indices[11];

Byte level(float power)
{
    if (!(power > 1e-12f))
        return 0;
    return static_cast<Byte>(std::min(240.f, 240.5f + 20 * std::log10(power)));
}

void fft()
{
    // Transform L+iR once. Adding the power in mirrored bins cancels the
    // cross terms even for perfectly anti-correlated stereo.
    for (unsigned step = 1; step < n; step *= 2) {
        for (unsigned base = 0; base < n; base += 2 * step) {
            for (unsigned k = 0; k < step; ++k) {
                const auto w = rotation[k * (n / 2) / step];
                const auto a = scratch[base + k], b = scratch[base + k + step];
                const float l = w.l * b.l - w.r * b.r, r = w.l * b.r + w.r * b.l;
                scratch[base + k] = {a.l + l, a.r + r};
                scratch[base + k + step] = {a.l - l, a.r - r};
            }
        }
    }
}
} // namespace

bool Analyzer::Timer::due(Word now, Word& missed)
{
    const auto count = (now - start) * frames_per_second / 1000;
    if (count == frames)
        return false;
    missed += count - frames - 1;
    frames = count;
    if (frames >= frames_per_second) {
        start += frames / frames_per_second * 1000;
        frames %= frames_per_second;
    }
    return true;
}

Byte Analyzer::configure(const hid::Streams& streams, Word rate, Word now)
{
    Byte mask = rate ? streams.capture(0) | streams.capture(1) << 1 : 0;
    Byte reset = rate_ == rate ? mask ^ active_ : 3;
    for (unsigned i = 0; i < 2; ++i) {
        if (epochs_[i] != streams.epoch(i))
            reset |= 1u << i;
        epochs_[i] = streams.epoch(i);
        if (reset & (1u << i))
            timers_[i] = {now, 0};
    }
    active_ = mask;
    rate_ = rate;
    if (reset & 1)
        smooth_[0] = smooth_[1] = 0;
    if (reset & 2) {
        level_ = octaves;
        if (mask & 2)
            reset_spectrum(rate);
    }
    return reset;
}

bool Analyzer::vu_due(Word now)
{
    return (active_ & 1) && timers_[0].due(now, missed_);
}

void Analyzer::vu(hid::Streams& streams, Statistics stats, Word now)
{
    if (!stats.samples) {
        streams.publish(0, now, 0, {});
        return;
    }
    Byte data[5]{};
    const float alpha = 1 - std::exp(-float(stats.samples) / (rms_ms / 1000.f * rate_));
    for (unsigned i = 0; i < 2; ++i) {
        smooth_[i] += alpha * (stats.squares[i] / stats.samples - smooth_[i]);
        data[i] = level(smooth_[i]);
        data[i + 2] = level(stats.peaks[i] * stats.peaks[i]);
    }
    data[4] = stats.clips;
    streams.publish(0, now, stats.peaks[0] || stats.peaks[1] ? 1 : 5, data);
}

void Analyzer::reset_spectrum(Word rate)
{
    first = 0;
    while (rate > 48000) {
        ++first;
        rate /= 2;
    }
    fill_ = 0;
    dropped_ = capture.drops();
    received_ = false;
    std::ranges::fill(indices, 0);
    std::ranges::fill(positions, 0);
    for (auto& block : regular)
        std::ranges::fill(block, Pair{});
    std::ranges::fill(final_stage, Pair{});
    for (auto& block : history)
        std::ranges::fill(block, Pair{});
    if (!rotation[0].l) {
        wide.initialize();
        narrow.initialize();
        for (unsigned i = 0; i < n; ++i) {
            const float phase = 2 * pi * i / n;
            if (i < n / 2)
                rotation[i] = {std::cos(phase), -std::sin(phase)};
            window[i] = .5f - .5f * std::cos(phase);
        }
    }
    float edge = 20;
    for (unsigned i = 0; i < spectrum_bands; ++i) {
        const float high = edge * 1.07460782832f; // 1000^(1/96)
        unsigned octave = 0;
        while (octave + 1 < octaves && high * (2u << octave) <= .32f * rate)
            ++octave;
        const float bins = float(n << octave) / rate;
        ranges[i] = {Byte(octave), Byte(std::ceil(edge * bins)), Byte(std::ceil(high * bins))};
        edge = high;
    }
}

void Analyzer::ingest(const Block& block)
{
    for (unsigned i = 0; i < block.count; ++i) {
        Pair value{block.pcm[i].left * 0x1p-31f, block.pcm[i].right * 0x1p-31f};
        for (unsigned stage = 0;; ++stage) {
            if (stage >= first) {
                unsigned o = stage - first;
                history[o][positions[o]++ & (n - 1)] = value;
                if (o == octaves - 1) {
                    if (fill_ < n)
                        ++fill_;
                    break;
                }
            }
            if (stage + 1 == first) {
                if (!wide.step(final_stage, indices[stage], value))
                    break;
            } else if (!narrow.step(regular[stage], indices[stage], value))
                break;
        }
    }
}

void Analyzer::transform(unsigned o)
{
    unsigned reverse = 0;
    for (unsigned i = 0; i < n; ++i) {
        auto x = history[o][(positions[o] + i) & (n - 1)];
        scratch[reverse] = {x.l * window[i], x.r * window[i]};
        unsigned bit = n / 2;
        while (bit && (reverse & bit)) {
            reverse ^= bit;
            bit >>= 1;
        }
        reverse ^= bit;
    }
    fft();
    auto norm = [](Pair x) { return x.l * x.l + x.r * x.r; };
    for (unsigned i = 0; i < spectrum_bands; ++i) {
        const auto range = ranges[i];
        if (range.octave != o)
            continue;
        float power = 0;
        for (unsigned k = range.begin; k < range.end; ++k)
            power += norm(scratch[k]) + norm(scratch[n - k]);
        // Parseval, mean of two channels, periodic Hann mean-square 3/8.
        levels_[i] = level(power * (4.f / (3 * n * n)));
    }
}

void Analyzer::service(hid::Streams& streams, Word now)
{
    if (!(active_ & 2))
        return;
    if (capture.drops() != dropped_) {
        capture.discard();
        reset_spectrum(rate_);
        level_ = octaves;
        ++missed_;
    }
    if (const auto* block = capture.front()) {
        ingest(*block);
        received_ = true;
        capture.pop();
    }
    if (timers_[1].due(now, missed_)) {
        if (!received_) {
            streams.publish(1, now, 0, {});
            level_ = octaves;
            return;
        }
        received_ = false;
        // A cold one-shot needs the bass window to contain more than its
        // nearly zero Hann tail. Leave time for both reports before expiry.
        if (!streams.subscribed(1) && fill_ < 3 * n / 4)
            return;
        if (level_ != octaves)
            ++missed_;
        level_ = 0;
        frame_time_ = now;
    }
    if (level_ == octaves)
        return;
    transform(level_++);
    if (level_ == octaves) {
        const bool silence = std::ranges::all_of(levels_, [](Byte b) { return !b; });
        streams.publish(1, frame_time_, 1 | (fill_ < n ? 2 : 0) | (silence ? 4 : 0), levels_);
    }
}
} // namespace mizunagi::analysis
