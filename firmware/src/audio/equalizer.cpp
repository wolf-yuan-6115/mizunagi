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

#include "equalizer.hpp"

#include <cmath>

namespace mizunagi::eq {
Processor processor;
Settings settings;

bool Band::valid() const
{
    const bool shelf = type == low_shelf || type == high_shelf;
    return enabled <= 1 && type <= notch && hz >= min_hz && hz <= max_hz &&
           q >= min_q && q <= (shelf ? max_slope : max_q) &&
           gain >= -max_band_gain && gain <= max_band_gain && (type < low_pass || gain == 0);
}

void Band::encode(Byte* p) const
{
    p[0] = type;
    p[1] = enabled;
    hid::write(p + 2, hz, 2);
    hid::write(p + 4, q, 2);
    hid::write(p + 6, gain, 2);
}

Band Band::decode(const Byte* p)
{
    return {Filter(p[0]), p[1], std::uint16_t(hid::read(p + 2, 2)), std::uint16_t(hid::read(p + 4, 2)),
            std::int16_t(hid::read(p + 6, 2))};
}

bool Profile::valid() const
{
    return manual <= 1 && gain >= min_preamp && gain <= max_preamp &&
           std::ranges::all_of(bands, &Band::valid);
}

namespace {
// Analogue prototype in prewarped frequency. The same numerator produces
// the state-variable mix and the magnitude used for combined headroom.
struct Response {
    float g2, k, lo, mid, hi;
    float power(float w2) const
    {
        float x = w2 / g2;
        float a = lo - hi * x, b = 1 - x;
        return (a * a + mid * mid * x) / (b * b + k * k * x);
    }
};

int headroom(std::span<const Response> sections)
{
    if (sections.empty())
        return 0;
    auto power = [&](float w2) {
        float p = 1;
        for (const auto& s : sections)
            p *= s.power(w2);
        return p;
    };
    float best = std::max(1.f, power(0));
    float high = 1;
    for (const auto& s : sections) {
        high *= s.hi * s.hi;
        best = std::max(best, power(s.g2));
    }
    // Cover DC through Nyquist, refining each sampled local maximum.
    float previous = power(0), current = power(1e-10f);
    for (float x = 1e-10f; x < 1e5f; x *= 1.05f) {
        const float next = power(x * 1.05f);
        if (current > previous && current >= next && current > 1.f) {
            best = std::max(best, current);
            float l = x / 1.05f, h = x * 1.05f;
            for (int i = 0; i < 12; ++i) {
                const float a = (2 * l + h) / 3, b = (l + 2 * h) / 3;
                float pa = power(a), pb = power(b);
                best = std::max(best, std::max(pa, pb));
                if (pa > pb)
                    h = b;
                else
                    l = a;
            }
        }
        previous = current;
        current = next;
    }
    return -int(std::ceil(1000.f * std::log10(std::max(high, best)) - 0.001f));
}
} // namespace

bool Processor::prepare(const Profile& profile, Word rate, bool live)
{
    if (!profile.valid() || !find_rate(rate) || (live && changing()))
        return false;
    auto& bank = banks_[active_ ^ 1];
    bank.count = 0;
    Response responses[band_count];
    for (const auto& b : profile.bands) {
        if (!b.enabled || (b.type < low_pass && !b.gain))
            continue;
        float g = std::tan(3.14159265359f * b.hz / rate);
        const float A = std::pow(10.f, b.gain / 4000.f);
        float k = 100.f / b.q, lo = 1, hi = 1, mid = 0;
        switch (b.type) {
        case peak:
            k /= A;
            mid = k * A * A;
            break;
        case low_shelf:
        case high_shelf:
            k = std::sqrt((A + 1 / A) * (k - 1) + 2);
            mid = k * A;
            if (b.type == low_shelf) {
                g /= std::sqrt(A);
                lo = A * A;
            } else {
                g *= std::sqrt(A);
                hi = A * A;
            }
            break;
        case low_pass:
            hi = 0;
            break;
        case high_pass:
            lo = 0;
            break;
        case notch:
            break;
        }
        // Positive g and damping give stable bilinear integrators. Avoid
        // subtracting nearly equal direct-form coefficients at 20 Hz.
        if (!(g > 0 && k > 0 && std::isfinite(g + k + A)))
            return false;
        float a1 = 1 / (1 + g * (g + k)), a2 = g * a1;
        responses[bank.count] = {g * g, k, lo, mid, hi};
        // The low-pass midpoint is state.low + g * band. Fold its
        // contribution into the output mix once, outside the DMA interrupt.
        const float low_mix = lo - hi;
        bank.filters[bank.count++] = {a1, a2, 2 * g, hi, mid - k * hi + g * low_mix, low_mix, {}, {}};
    }
    gain_ = profile.manual ? profile.gain : headroom({responses, bank.count});
    bank.scale = gain_ ? std::pow(10.f, gain_ / 2000.f) : 1;
    if (live)
        transition_.store(fade_out, std::memory_order_release);
    else {
        active_ ^= 1;
        transition_.store(idle, std::memory_order_release);
    }
    return true;
}

hid::Status command(const hid::Report& r, hid::Report& out, Word rate, bool live)
{
    auto& s = settings;
    const auto* p = r.payload();
    out.put(0, s.version);
    if (r.opcode() == hid::eq_state) {
        out.put(4, s.active, 1);
        out.put(5, s.startup, 1);
        out.put(6, s.dirty(), 1);
        out.put(7, s.working.manual, 1);
        out.put(8, processor.gain(), 2);
        out.put(10, s.working.gain, 2);
        out.put(12, processor.clips(0));
        out.put(16, processor.clips(1));
        out.put(20, processor.faults());
        out.put(24, processor.changing(), 1);
        return hid::ok;
    }
    if (r.opcode() == hid::read_profile) {
        if (*p > profile_count)
            return hid::invalid;
        const auto& profile = *p ? s.slots[*p - 1] : s.working;
        out[14] = 2;
        out.put(4, *p, 1);
        out.put(5, profile.manual, 1);
        out.put(6, profile.gain, 2);
        for (unsigned i = 0; i < 5; ++i)
            profile.bands[5 * r.page() + i].encode(out.payload() + 8 + i * 8);
        out[12] = 48;
        return hid::ok;
    }
    if (hid::read(p) != s.version)
        return hid::stale;
    auto candidate = s.working;
    auto slot = s.active;
    if (r.opcode() == hid::select_profile) {
        slot = p[4];
        if (!slot || slot > profile_count)
            return hid::invalid;
        candidate = s.slots[slot - 1];
    } else if (r.opcode() == hid::preview) {
        if (!p[4] && r.payload_length() == 8) {
            candidate.manual = p[5];
            candidate.gain = std::int16_t(hid::read(p + 6, 2));
        } else if (p[4] && p[4] <= band_count && r.payload_length() == 13) {
            candidate.bands[p[4] - 1] = Band::decode(p + 5);
        } else
            return hid::invalid;
    } else
        return hid::unsupported;
    if (!candidate.valid())
        return hid::invalid;
    if (live && processor.changing())
        return hid::busy;
    if (!processor.prepare(candidate, rate, live))
        return hid::invalid;
    s.active = slot;
    s.working = candidate;
    out.put(0, ++s.version);
    return hid::ok;
}
} // namespace mizunagi::eq
