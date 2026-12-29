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

#include "capabilities.hpp"

#include "audio/analysis.hpp"
#include "audio/equalizer.hpp"

namespace mizunagi::hid {
namespace {

enum Feature : Byte {
    diagnostics = 1 << 0,
    equalizer = 1 << 1,
    vu = 1 << 2,
    spectrum = 1 << 3,
    persistence = 1 << 4,
};

void encode_eq_limits(Report& out)
{
    static_assert(rates.size() == 8);
    for (unsigned i = 0; i < rates.size(); ++i)
        out.put(i * 4, rates[i].hz);
    out.put(32, eq::profile_count, 1);
    out.put(33, eq::band_count, 1);
    out.put(34, (1u << (eq::notch + 1)) - 1, 1);
    out.put(35, eq::min_q, 1);
    out.put(36, eq::min_hz, 2);
    out.put(38, eq::max_hz, 2);
    out.put(40, eq::max_q, 2);
    out.put(42, eq::max_band_gain, 2);
    out.put(44, eq::min_preamp, 2);
    out.put(46, eq::max_preamp, 2);
}

void encode_measurements(Report& out)
{
    out.put(0, Streams::heartbeat_ms, 2);
    out.put(2, Streams::ttl, 2);
    out.put(4, 0b11, 1); // VU and spectrum stream mask
    out.put(5, analysis::spectrum_hz, 1);
    out.put(6, analysis::spectrum_bands, 1);
    out.put(7, 2, 1); // Two spectrum reports per frame
    out.put(8, 20, 2);
    out.put(10, 20000, 2);
    out.put(12, analysis::rms_ms, 2);
    out.put(14, -12000, 2); // Floor and step in hundredths of a dBFS
    out.put(16, 50, 1);
    out.put(17, eq::max_slope, 1);
    out.put(18, 100, 1); // Fixed-point scale for Q, S and dB
    out.put(19, vu_report_id, 1);
    out.put(20, spectrum_report_id, 1);
    out.put(21, 1, 1); // Exponentially averaged mean square
}

} // namespace

void Capabilities::encode(Report& out, Availability state) const
{
    constexpr Byte base = diagnostics | equalizer;
    constexpr Byte meters = vu | spectrum;
    const Byte built = base | meters | (supports_writes ? persistence : 0);
    out[14] = 3;
    switch (out.page()) {
    case 0: {
        const Byte available = base | (state.high_speed && state.pcm_ready ? meters : 0) |
                               (supports_writes && state.can_save ? persistence : 0);
        out.put(0, built, 1);
        out.put(1, available, 1);
        out.put(2, state.high_speed, 1);
        out.put(3, MIZUNAGI_USB_CDC, 1);
        out.put(4, rate_mask, 1);
        out.put(5, report_bytes, 1);
        out.put(6, revision, 1);
        out.put(7, amp_enabled, 1);
        out.put(8, identity.vid, 2);
        out.put(10, identity.pid, 2);
        constexpr char build[] = "Mizunagi " __DATE__ " " __TIME__;
        for (unsigned i = 0; i < sizeof(build); ++i)
            out.put(12 + i, build[i], 1);
        break;
    }
    case 1:
        encode_eq_limits(out);
        break;
    case 2:
        encode_measurements(out);
        out.put(22, qualified ? built : 0, 1);
        out.put(23, led_refresh_hz, 1); // Combined VU and LED report cadence
        break;
    }
}
} // namespace mizunagi::hid
