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

#include "controls/controls.hpp"
#include "audio/playback.hpp"

#include <optional>

namespace mizunagi {

class InterruptGuard {
public:
    InterruptGuard();
    ~InterruptGuard();

    InterruptGuard(const InterruptGuard&) = delete;
    InterruptGuard& operator=(const InterruptGuard&) = delete;

private:
    std::uint32_t primask_;
};

struct Counters {
    volatile std::uint32_t usb_packets{};
    volatile std::uint32_t malformed_packets{};
    volatile std::uint32_t overruns{};
    volatile std::uint32_t underrun_blocks{};
    volatile std::uint32_t stream_faults{};
    volatile std::uint32_t usb_transfer_errors{};
    volatile std::uint32_t vbus_edges{};
    volatile std::uint32_t ignored_dips{};
    volatile std::uint32_t vbus_interruptions{};
    volatile std::uint32_t usb_resets{};
    volatile std::uint32_t usb_resumes{};
    volatile std::uint32_t led_errors{};
};

extern Counters counters;

struct AudioPowerState {
    bool avcc;
    bool dvdd;
    bool analog;
    bool mclk;
    bool reset_released;
    bool amp_requested;
};

class Board final : public PlaybackHardware {
public:
    Board(bool amp_enabled, bool jack_active_high);
    void initialize();

    static std::uint32_t milliseconds();
    static void storage_timeout();
    static unsigned stack_margin();
    static std::uint64_t uptime_milliseconds(); // Foreground snapshot of both tick counters.
    bool jack_confirmed();
    static bool button_pressed(unsigned pin);
    static bool vbus_valid();
    bool converter_starting();

    void output(Output signal, bool high) override;
    bool dac_identified() override;
    bool configure_dac() override;
    bool mute(bool enabled) override;
    bool bias_to_ground() override;
    bool attenuation(std::uint8_t code) override;
    bool start_sai(const Rate& rate, std::uint32_t session) override;
    void stop_sai() override;
    void silence() override;
    bool locked() const override;
    std::uint32_t lock_sequence() const override;
    void capture_lock_loss(std::uint32_t qualified_lock) override;
    bool data_ready() const override;
    bool accepting() const { return accepting_.load(std::memory_order_acquire); }
    void suppress(bool enable);
    bool suppressed() const { return suppression_.load(std::memory_order_acquire) == 4; }
    void amp_off() override;
    AmpEnable amp_on(std::uint32_t interlock, std::uint32_t qualified_lock) override;

    // IRQ entry points clear the amp in hardware before publishing state to the foreground.
    void unsafe_stop();
    void revoke_amp_permission();
    std::uint32_t interlock() const;
    std::uint32_t stop_sequence() const;
    void audio_dma_complete();
    void audio_error(const char* cause);
    const char* fault_cause() const { return fault_cause_; }
    void jack_edge();
    void lock_edge();

    void receive(std::uint32_t session, std::span<const std::byte> packet, std::uint32_t rearm_cycles);
    AudioTiming audio_timing() const;
    static bool audio_dma_near_reload();
    std::optional<unsigned> dma_position(std::uint32_t session) const;
    unsigned queued_frames() const;
    static AudioPowerState audio_power_state();
    bool read_diagnostic_dac(std::uint8_t address, std::uint8_t& value);

private:
    struct LockEdge {
        std::uint32_t sequence, ms, sai, pll, dma;
        bool vbus;
    };

    bool jack_inserted() const;
    bool refill(std::span<StereoFrame> block);
    bool read_dac(std::uint8_t address, std::uint8_t& value);
    bool write_dac(std::uint8_t address, std::uint8_t value);
    bool dac_update(std::uint8_t address, std::uint8_t mask, std::uint8_t value);

    bool amp_enabled_;
    bool jack_active_high_;
    std::optional<std::uint32_t> converter_started_at_;
    std::atomic<std::uint32_t> active_session_{};
    std::atomic<std::uint32_t> safety_generation_{};
    std::atomic<std::uint32_t> stop_sequence_{};
    std::atomic<std::uint32_t> lock_sequence_{};
    std::optional<LockEdge> last_fall_;
    AudioTiming timing_;
    const char* volatile fault_cause_{};
    JackDetect jack_;
    std::atomic<unsigned> suppression_{};
    std::atomic<bool> accepting_{};
    std::atomic<bool> primed_{};
    unsigned block_frames_{};
    unsigned prefill_frames_{};
    unsigned missed_blocks_{};
};

} // namespace mizunagi
