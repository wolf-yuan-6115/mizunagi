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

#include "suites.hpp"

#include "audio/audio.hpp"
#include "audio/playback.hpp"

#include <cassert>
#include <cstdint>
#include <vector>

namespace mizunagi::tests {
namespace {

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
    void capture_lock_loss(std::uint32_t) override
    {
        assert(!amp && !muted && running_rate);
        ++lock_captures;
    }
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
    unsigned lock_captures{};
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
    assert(hw.running_rate == 48000 && hw.muted && hw.last_attenuation == 241);
    playback.service(155, request);
    assert(hw.amp && hw.muted);
    volume.set_usb_volume(-123 * 256);
    playback.service(190, request);
    playback.service(191, request);
    assert(hw.amp && !hw.muted && hw.last_attenuation == 246);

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

void depth_change_test()
{
    Volume volume(120);
    FakeBoard hw;
    Playback playback(hw, volume, true);
    PlaybackRequest request{find_rate(48000), 1, 0, 0, true, 32};
    unsigned now = 0;
    while (now < 200)
        playback.service(now++, request);
    for (unsigned depth : {16, 24, 32}) {
        assert(hw.amp && !hw.muted);
        request.bit_depth = depth;
        ++request.session;
        hw.prefilled = false;
        playback.service(now++, request);
        assert(!hw.amp && hw.muted);
        for (unsigned i = 0; i < 60; ++i)
            playback.service(now++, request);
        assert(!hw.amp && hw.muted && hw.running_rate == 48000);
        hw.prefilled = true;
        for (unsigned i = 0; i < 40; ++i)
            playback.service(now++, request);
        assert(hw.amp && !hw.muted && !hw.bias_commands && hw.events.size() == 5);
    }
}

void late_pcm_test()
{
    Volume volume(120);
    volume.set_usb_volume(-80 * 256);
    FakeBoard hw;
    hw.prefilled = false;
    Playback playback(hw, volume, true);
    const PlaybackRequest request{find_rate(48000), 1, 0, 0, true};
    for (unsigned ms = 0; ms <= 400; ++ms) {
        playback.service(ms, request);
    }
    assert(hw.running_rate == 48000 && hw.muted && !hw.amp && hw.events.size() == 5);
    assert(hw.last_attenuation == 160);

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
    volume.set_usb_volume(0);
    ++request.session;
    for (unsigned ms = 300; ms < 550; ++ms) {
        playback.service(ms, request);
    }
    assert(!hw.amp && hw.running_rate == 48000 && !hw.muted && hw.last_attenuation == 160);
}

void lock_capture_test()
{
    for (bool forced : {false, true}) {
        Volume volume(120);
        FakeBoard hw;
        Playback playback(hw, volume, true);
        PlaybackRequest request{find_rate(48000), 1, 0, 0, true};
        for (unsigned ms = 0; ms < 210; ++ms) {
            playback.service(ms, request);
        }
        assert(hw.amp && !hw.muted && hw.lock_captures == 0);
        if (forced) {
            // The IRQ dropped the amp and lock returned before the next service.
            hw.amp_off();
            hw.lock_edges += 2;
            ++request.stop_sequence;
        } else {
            hw.lock = false;
        }
        playback.service(210, request);
        playback.service(211, request);
        assert(hw.lock_captures == 1 && !hw.amp && hw.muted);
    }
}

void console_shutdown_test()
{
    Volume volume(120);
    FakeBoard hw;
    Playback playback(hw, volume, true);
    const PlaybackRequest request{find_rate(48000), 1, 0, 0, true};
    assert(playback.dac_access() == DacAccess::off && hw.events.empty());
    playback.service(0, request);
    assert(playback.dac_access() == DacAccess::busy);
    for (unsigned ms = 1; ms <= 200; ++ms) {
        playback.service(ms, request);
    }
    assert(playback.dac_access() == DacAccess::ready && hw.amp && hw.running_rate == 48000);

    playback.request_shutdown();
    assert(!hw.amp && hw.running_rate == 48000);
    playback.service(201, request);
    assert(hw.muted && playback.dac_access() == DacAccess::busy);
    playback.service(206, request);
    assert(hw.bias_commands == 1 && hw.running_rate == 48000);
    playback.service(326, request);
    assert(hw.running_rate == 0);
    playback.service(331, request);
    assert((hw.events == std::vector<unsigned>{1, 3, 5, 7, 9, 8, 4, 2, 0, 6}));
    assert(playback.dac_access() == DacAccess::off && !playback.shutdown_complete());
    playback.service(430, request);
    assert(!playback.shutdown_complete());
    playback.service(431, request);
    assert(playback.shutdown_complete());
    playback.service(600, request);
    assert(hw.events.size() == 10 && !hw.amp);
}

} // namespace

void test_playback()
{
    playback_test();
    depth_change_test();
    late_pcm_test();
    amp_interlock_test();
    lock_capture_test();
    cold_restart_wrap_test();
    fault_and_bench_test();
    console_shutdown_test();
}

} // namespace mizunagi::tests
