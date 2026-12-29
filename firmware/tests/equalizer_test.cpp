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

#include "audio/equalizer.hpp"

#include <cassert>
#include <cmath>
#include <numbers>
#include <cstdio>

namespace mizunagi::tests {
using namespace eq;
namespace {
// Direct-form reference using the Audio EQ Cookbook equations.
struct Reference {
    double a0, a1, a2, b0, b1, b2, x1{}, x2{}, y1{}, y2{};
    Reference(Band b, double rate)
    {
        double w = 2 * std::numbers::pi * b.hz / rate, c = cos(w), a = pow(10., b.gain / 4000.);
        double alpha = sin(w) * 50 / b.q;
        a0 = 1 + alpha;
        a1 = -2 * c;
        a2 = 1 - alpha;
        switch (b.type) {
        case peak:
            a0 = 1 + alpha / a;
            a2 = 1 - alpha / a;
            b0 = 1 + alpha * a;
            b1 = -2 * c;
            b2 = 1 - alpha * a;
            break;
        case high_shelf:
        case low_shelf: {
            const double d = b.type == high_shelf ? -1 : 1;
            double t = sin(w) * sqrt(a) * sqrt((a + 1 / a) * (100. / b.q - 1) + 2);
            a0 = a + 1 + d * (a - 1) * c + t;
            a1 = -2 * (d * (a - 1) + (a + 1) * c);
            a2 = a0 - 2 * t;
            b0 = a * (a + 1 - d * (a - 1) * c + t);
            b1 = 2 * a * (d * (a - 1) - (a + 1) * c);
            b2 = b0 - 2 * a * t;
            break;
        }
        case low_pass:
            b0 = b2 = (1 - c) / 2;
            b1 = 1 - c;
            break;
        case high_pass:
            b0 = b2 = (1 + c) / 2;
            b1 = -1 - c;
            break;
        case notch:
            b0 = b2 = 1;
            b1 = -2 * c;
            break;
        }
    }
    double step(double x)
    {
        const double y = (b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
};
} // namespace

// The small pole separation here is lost in single-precision direct form.
static void test_bass_precision()
{
    Processor dsp{};
    Profile p{};
    p.manual = 1;
    p.bands[0] = {peak, 1, 20, 1000, 600};
    assert(dsp.prepare(p, 384000, false));
    double power = 0;
    StereoFrame block[384];
    for (unsigned ms = 0; ms < 2000; ++ms) {
        for (unsigned i = 0; i < 384; ++i) {
            const double t = (384 * ms + i) / 384000.;
            const auto x = std::int32_t(1e8 * std::sin(2 * std::numbers::pi * 20 * t));
            block[i] = {x, -x};
        }
        dsp.process(block);
        if (ms >= 1500) {
            for (auto sample : block) {
                assert(sample.left == -sample.right);
                power += double(sample.left) * sample.left;
            }
        }
    }
    const double gain = 10 * std::log10(power / (192000 * 5e15));
    std::printf("20 Hz at 384 kHz, Q 10, +6 dB: %.4f dB\n", gain);
    assert(std::abs(gain - 6) < 0.02);
}

void test_equalizer()
{
    test_bass_precision();
    Profile p{};
    Processor dsp{};
    StereoFrame pair[]{{INT32_MAX, INT32_MIN}, {1, -1}};
    assert(dsp.prepare(p, 48000, false));
    dsp.process(pair);
    assert(pair[0].left == INT32_MAX && pair[0].right == INT32_MIN && pair[1].left == 1);
    p.manual = 1;
    double worst = 0;
    for (auto rate : rates)
        for (int type = 0; type < 6; ++type)
            for (int hz : {20, 1000, 20000})
                for (bool high : {false, true}) {
                    auto& band = p.bands[0];
                    band = {Filter(type), 1, std::uint16_t(hz),
                            std::uint16_t(!high                                     ? 10
                                          : type == low_shelf || type == high_shelf ? 100
                                                                                    : 1000),
                            std::int16_t(type < 3 ? (high ? 1200 : -1200) : 0)};
                    assert(dsp.prepare(p, rate.hz, false));
                    Reference reference(band, rate.hz);
                    StereoFrame block[128];
                    int n = 0;
                    for (int j = 0; j < 128; ++j) {
                        double expected[128];
                        for (int i = 0; i < 128; ++i, ++n) {
                            const int x = n == 0     ? 100000000
                                          : n < 128  ? 0
                                          : n < 1024 ? 100000000
                                                     : int(100000000 * sin(n * n * 0.00005));
                            block[i] = {x, 0};
                            expected[i] = reference.step(x);
                        }
                        dsp.process(block);
                        for (int i = 0; i < 128; ++i) {
                            assert(!block[i].right);
                            worst = std::max(worst, std::abs(expected[i] - block[i].left) / 2147483648.);
                        }
                    }
                }
    std::printf("Maximum normalized filter error %.9f\n", worst);
    assert(worst < 0.0001 && !dsp.faults());
    p.manual = 0;
    p.bands[0] = {peak, 1, 20, 1000, 600};
    assert(dsp.prepare(p, 384000, false) && dsp.gain() == -600);
    p.bands.fill(p.bands[0]);
    assert(dsp.prepare(p, 384000, false) && std::abs(dsp.gain() + 6000) <= 1);
    p = {};
    p.manual = 1;
    p.gain = 600;
    assert(dsp.prepare(p, 48000, false));
    dsp.process(pair);
    assert(dsp.clips(0) == 1 && dsp.clips(1) == 1);
    assert(dsp.prepare({}, 48000, true));
    dsp.process(pair);
    assert(dsp.changing() && pair[1].left == 0);
    assert(!dsp.prepare(p, 48000, true));
    dsp.process(pair);
    assert(!dsp.changing());
    hid::Report r{16, 1, hid::preview, 0, 1}, out;
    r.put(0, 1);
    r.put(4, 0, 1);
    r.put(5, 1, 1);
    r.put(6, -100, 2);
    assert(command(r, out, 48000, false) == hid::ok && eq::settings.dirty());
    assert(command(r, out, 48000, false) == hid::stale);
    r.put(0, 2);
    r.put(6, 601, 2);
    assert(command(r, out, 48000, false) == hid::invalid && eq::settings.version == 2);
    r[2] = hid::select_profile;
    r[12] = 5;
    r.put(4, 3, 1);
    assert(command(r, out, 48000, false) == hid::ok && !eq::settings.dirty());
}
} // namespace mizunagi::tests
