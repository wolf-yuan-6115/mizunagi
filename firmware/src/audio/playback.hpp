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

#pragma once

#include "audio.hpp"

namespace mizunagi {

enum class Output { avdd, dvdd, mclk, analog, reset };
enum class AmpEnable { enabled, request_changed, lock_changed };
enum class DacAccess { off, busy, ready };

class PlaybackHardware {
public:
    virtual void output(Output signal, bool high) = 0;
    virtual bool dac_identified() = 0;
    virtual bool configure_dac() = 0;
    virtual bool mute(bool enabled) = 0;
    virtual bool bias_to_ground() = 0;
    virtual bool attenuation(std::uint8_t code) = 0;
    virtual bool start_sai(const Rate& rate, std::uint32_t session) = 0;
    virtual void stop_sai() = 0;
    virtual void silence() = 0;
    virtual bool locked() const = 0;
    virtual std::uint32_t lock_sequence() const = 0;
    virtual void capture_lock_loss(std::uint32_t qualified_lock) = 0;
    virtual bool data_ready() const = 0;
    virtual void amp_off() = 0;
    virtual AmpEnable amp_on(std::uint32_t interlock, std::uint32_t qualified_lock) = 0;
};

struct PlaybackRequest {
    const Rate* rate{}; // null when USB has no active playback interface
    std::uint32_t session{};
    std::uint32_t stop_sequence{}; // detach, reset, suspend, jack or hardware fault
    std::uint32_t interlock{};
    bool plug_confirmed{};
    std::uint8_t bit_depth{};
};

class Playback {
public:
    Playback(PlaybackHardware& hw, const Volume& volume, bool analog_enabled)
        : hw_(hw), volume_(volume), analog_enabled_(analog_enabled) {}

    void service(std::uint32_t now, const PlaybackRequest& request);
    unsigned phase() const { return static_cast<unsigned>(state_); }
    const char* phase_name() const;
    const char* fault_reason() const { return fault_reason_; }
    std::uint32_t fault_count() const { return fault_count_; }
    DacAccess dac_access() const;
    void request_shutdown();
    bool shutdown_complete() const { return shutting_down_ && state_ == State::off && !off_guard_; }

private:
    enum class State {
        off, avdd_wait, dvdd_wait, reset_wait, probe, qualify, prefill, amp_wait, running,
        warm_wait, amp_off_guard, bias_down, rail_guard,
    };

    void begin_shutdown(std::uint32_t now);
    void restart_sai(std::uint32_t now, const PlaybackRequest& request);
    void qualify_lock(std::uint32_t now);
    bool qualified_lock_present() const;
    void switch_off_rails(std::uint32_t now);
    void fault(std::uint32_t now, const char* reason);

    PlaybackHardware& hw_;
    const Volume& volume_;
    bool analog_enabled_;
    State state_{State::off};
    const Rate* rate_{};
    std::uint32_t session_{};
    std::uint32_t blocked_session_{};
    std::uint32_t stop_sequence_{};
    std::uint32_t deadline_{};
    std::uint32_t bias_ready_at_{};
    std::uint32_t probe_at_{};
    std::uint32_t lock_since_{};
    std::uint32_t lock_sequence_{};
    std::uint32_t ramp_at_{};
    std::uint32_t fault_count_{};
    const char* fault_reason_{};
    std::uint8_t applied_attenuation_{startup_attenuation};
    std::uint8_t bit_depth_{};
    bool off_guard_{};
    bool bias_ramping_{};
    bool session_blocked_{};
    bool dac_ready_{};
    bool lock_seen_{};
    bool muted_{true};
    bool shutting_down_{};
};

} // namespace mizunagi
