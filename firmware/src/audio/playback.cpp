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

#include "playback.hpp"

#include <algorithm>

namespace mizunagi {
namespace {

bool reached(std::uint32_t now, std::uint32_t deadline)
{
    return static_cast<std::int32_t>(now - deadline) >= 0;
}

} // namespace

const char* Playback::phase_name() const
{
    switch (state_) {
    case State::off: return "off";
    case State::avdd_wait: return "AVCC settling";
    case State::dvdd_wait: return "DVDD settling";
    case State::reset_wait: return "clock and analog rails settling";
    case State::probe: return "probing DAC";
    case State::qualify: return "qualifying DPLL lock";
    case State::prefill: return "waiting for PCM and bias";
    case State::amp_wait: return "amp settling";
    case State::running: return "running";
    case State::warm_wait: return "changing PCM format";
    case State::amp_off_guard: return "amp off guard";
    case State::bias_down: return "ramping bias down";
    case State::rail_guard: return "rail off guard";
    }
    return "unknown";
}

DacAccess Playback::dac_access() const
{
    if (state_ == State::off) {
        return DacAccess::off;
    }
    return dac_ready_ && state_ >= State::qualify && state_ <= State::running ? DacAccess::ready : DacAccess::busy;
}

void Playback::request_shutdown()
{
    shutting_down_ = true;
    hw_.amp_off();
    hw_.silence();
}

void Playback::begin_shutdown(std::uint32_t now)
{
    hw_.amp_off();
    // A lock IRQ can force shutdown before the running state sees the loss.
    if (state_ == State::running && !qualified_lock_present()) {
        hw_.capture_lock_loss(lock_sequence_);
    }
    if (dac_ready_) {
        hw_.mute(true);
    }
    hw_.silence();
    deadline_ = now + 5;
    state_ = State::amp_off_guard;
}

void Playback::fault(std::uint32_t now, const char* reason)
{
    blocked_session_ = session_;
    session_blocked_ = true;
    begin_shutdown(now);
    fault_reason_ = reason;
    ++fault_count_;
}

void Playback::restart_sai(std::uint32_t now, const PlaybackRequest& request)
{
    rate_ = request.rate;
    bit_depth_ = request.bit_depth;
    session_ = request.session;
    muted_ = true;
    applied_attenuation_ = volume_.startup_code();
    if (!hw_.attenuation(applied_attenuation_) || !hw_.start_sai(*rate_, session_)) {
        fault(now, "DAC attenuation or SAI startup failed");
        return;
    }
    qualify_lock(now);
}

void Playback::qualify_lock(std::uint32_t now)
{
    lock_seen_ = false;
    deadline_ = now + 250;
    state_ = State::qualify;
}

bool Playback::qualified_lock_present() const
{
    return hw_.lock_sequence() == lock_sequence_ && hw_.locked();
}

void Playback::switch_off_rails(std::uint32_t now)
{
    hw_.output(Output::reset, false);
    hw_.stop_sai();
    hw_.output(Output::mclk, false);
    hw_.output(Output::dvdd, false);
    dac_ready_ = false;
    bias_ramping_ = false;
    deadline_ = now + 5;
    state_ = State::rail_guard;
}

void Playback::service(std::uint32_t now, const PlaybackRequest& request)
{
    if (bias_ramping_ && reached(now, bias_ready_at_)) {
        bias_ramping_ = false;
    }
    bool force_stop = request.stop_sequence != stop_sequence_;
    stop_sequence_ = request.stop_sequence;
    bool wanted = request.rate && (!analog_enabled_ || request.plug_confirmed) &&
                  (!session_blocked_ || request.session != blocked_session_);
    if (shutting_down_) {
        force_stop = true;
        wanted = false;
    }

    if (state_ >= State::avdd_wait && state_ <= State::warm_wait && (force_stop || !wanted)) {
        // An ordinary alt-0 stop can soft-mute before cutting the amp request.
        if (!force_stop && dac_ready_ && state_ == State::running && qualified_lock_present()) {
            hw_.mute(true);
        }
        begin_shutdown(now);
        return;
    }

    if (state_ >= State::qualify && state_ <= State::running &&
        (request.rate != rate_ || request.session != session_)) {
        if (request.rate == rate_ && request.bit_depth == bit_depth_) {
            begin_shutdown(now);
            return;
        }
        if (!hw_.mute(true)) {
            fault(now, "DAC mute failed during format change");
            return;
        }
        hw_.amp_off();
        hw_.silence();
        deadline_ = now + 5;
        state_ = State::warm_wait;
        return;
    }

    switch (state_) {
    case State::off:
        if (off_guard_ && reached(now, deadline_)) {
            off_guard_ = false;
        }
        if (wanted && !off_guard_) {
            session_blocked_ = false;
            session_ = request.session;
            hw_.output(Output::avdd, true);
            deadline_ = now + 5;
            state_ = State::avdd_wait;
        }
        break;
    case State::avdd_wait:
        if (reached(now, deadline_)) {
            hw_.output(Output::dvdd, true);
            deadline_ = now + 5;
            state_ = State::dvdd_wait;
        }
        break;
    case State::dvdd_wait:
        if (reached(now, deadline_)) {
            hw_.output(Output::mclk, true);
            hw_.output(Output::analog, true);
            deadline_ = now + 25;
            state_ = State::reset_wait;
        }
        break;
    case State::reset_wait:
        if (reached(now, deadline_)) {
            hw_.output(Output::reset, true);
            bias_ready_at_ = now + 120;
            bias_ramping_ = true;
            deadline_ = now + 25;
            probe_at_ = now;
            state_ = State::probe;
        }
        break;
    case State::probe:
        if (reached(now, deadline_)) {
            fault(now, "DAC identification timed out");
        } else if (reached(now, probe_at_)) {
            probe_at_ = now + 1;
            if (hw_.dac_identified()) {
                dac_ready_ = true;
                if (hw_.configure_dac()) {
                    restart_sai(now, request);
                } else {
                    fault(now, "DAC configuration failed");
                }
            }
        }
        break;
    case State::qualify: {
        const auto lock_sequence = hw_.lock_sequence();
        if (hw_.locked()) {
            if (!lock_seen_ || lock_sequence != lock_sequence_) {
                lock_seen_ = true;
                lock_sequence_ = lock_sequence;
                lock_since_ = now;
            }
        } else {
            lock_seen_ = false;
        }
        const auto locked_at = lock_since_ + 10;
        if (!lock_seen_ || !reached(now, locked_at) || !reached(deadline_, locked_at)) {
            if (reached(now, deadline_)) {
                fault(now, "DPLL lock timed out");
            }
            break;
        }
        state_ = State::prefill;
        [[fallthrough]];
    }
    case State::prefill:
        if (!qualified_lock_present()) {
            qualify_lock(now);
            break;
        }
        if (bias_ramping_ || !hw_.data_ready()) {
            break;
        }
        if (analog_enabled_) {
            const auto result = hw_.amp_on(request.interlock, lock_sequence_);
            if (result == AmpEnable::lock_changed) {
                qualify_lock(now);
            }
            if (result != AmpEnable::enabled) {
                break;
            }
        }
        deadline_ = now + (analog_enabled_ ? 35 : 0);
        state_ = State::amp_wait;
        break;
    case State::amp_wait:
        if (!qualified_lock_present()) {
            hw_.amp_off();
            qualify_lock(now);
        } else if (reached(now, deadline_)) {
            const auto startup = volume_.startup_code();
            if (startup > applied_attenuation_) {
                if (!hw_.attenuation(startup)) {
                    fault(now, "DAC startup attenuation failed");
                    break;
                }
                applied_attenuation_ = startup;
            }
            ramp_at_ = now;
            state_ = State::running;
        }
        break;
    case State::running: {
        if (!hw_.locked()) {
            fault(now, "DPLL lock lost");
            break;
        }
        const bool desired_mute = volume_.muted();
        if (muted_ != desired_mute) {
            if (!hw_.mute(desired_mute)) {
                fault(now, "DAC mute update failed");
                break;
            }
            muted_ = desired_mute;
        }
        if (reached(now, ramp_at_)) {
            ramp_at_ = now + 2;
            const auto target = volume_.attenuation();
            if (applied_attenuation_ != target) {
                const auto next = static_cast<std::uint8_t>(
                    applied_attenuation_ + (applied_attenuation_ < target ? 1 : -1));
                if (!hw_.attenuation(next)) {
                    fault(now, "DAC volume update failed");
                    break;
                }
                applied_attenuation_ = next;
            }
        }
        break;
    }
    case State::warm_wait:
        if (reached(now, deadline_)) {
            hw_.stop_sai();
            restart_sai(now, request);
        }
        break;
    case State::amp_off_guard:
        if (reached(now, deadline_)) {
            if (dac_ready_ && hw_.bias_to_ground()) {
                deadline_ = now + 120;
                state_ = State::bias_down;
            } else {
                switch_off_rails(now);
            }
        }
        break;
    case State::bias_down:
        if (reached(now, deadline_)) {
            switch_off_rails(now);
        }
        break;
    case State::rail_guard:
        if (reached(now, deadline_)) {
            hw_.output(Output::avdd, false);
            hw_.output(Output::analog, false);
            deadline_ = now + 100;
            off_guard_ = true;
            state_ = State::off;
        }
        break;
    }
}

} // namespace mizunagi
