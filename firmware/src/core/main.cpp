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

#include "audio/analysis.hpp"
#include "board/board.hpp"
#include "console/console.hpp"
#include "controls/controls.hpp"
#include "controls/led.hpp"
#include "console/log.hpp"
#include "settings.hpp"
#include "console/uart.hpp"
#include "usb/control.hpp"
#include "usb/usb_audio.hpp"

#include "fsl_device_registers.h"

void firmware_main()
{
    using namespace mizunagi;
    Board board(settings::amp_enabled, settings::jack_active_high);
    Volume volume(settings::loudest);
    UsbAudio usb(board, volume, settings::identity, settings::rate_mask);
    Playback playback(board, volume, settings::amp_enabled);
    LedStrip leds;
    LedRefresh led_refresh;
    LedDisplay display(settings::loudest);
    VolumeButtons volume_buttons;
    DebouncedButton mode;
    Console console(board, usb, playback);
    static hid::Control hid_control(usb, board, console);

    board.initialize();
    hid_control.initialize();
    uart::initialize();
#if MIZUNAGI_USB_CDC
    logging::set_mirror([](std::span<const char> line) { UsbAudio::cdc().mirror(line); });
#endif
    logging::write(logging::Level::info, "boot", "Mizunagi boot, headphone amp %s",
                   settings::amp_enabled ? "enabled" : "disabled");
    leds.initialize();
    if (!usb.start()) {
        board.amp_off();
        logging::write(logging::Level::error, "usb", "Startup failed");
        for (;;) {
            console.service(Board::milliseconds());
            __WFI();
        }
    }

    auto previous_usb = usb.state();
    const char* previous_phase = playback.phase_name();
    std::uint32_t playback_faults = 0;
    std::uint32_t stream_faults = 0;
    std::uint32_t led_errors = 0;
    bool previous_plug = false;
    for (;;) {
        usb.sample_vbus();
        const auto now = Board::milliseconds();
        const bool refresh = led_refresh.due(now);
        const auto state = usb.display_state(refresh);
        const bool buttons_enabled = state.link != DisplayLink::off;
        const auto press = volume_buttons.update(Board::button_pressed(18), Board::button_pressed(17),
                                                 now, buttons_enabled);
        const bool change_mode = mode.pressed(Board::button_pressed(16), now, buttons_enabled);
        const auto button = change_mode ? DisplayButton::mode :
            press != VolumePress::none ? DisplayButton::volume : DisplayButton::none;
        if ((press == VolumePress::up || press == VolumePress::down) && volume.step(press == VolumePress::up)) {
            usb.local_volume_changed();
        }
        const auto request = usb.request();
        const bool plug_changed = request.plug_confirmed != previous_plug;
        previous_plug = request.plug_confirmed;
        playback.service(now, request);
        const auto usb_state = usb.state();
        if (usb_state != previous_usb) {
            logging::write(logging::Level::info, "usb", "%s config=%u alt=%u suspend=%u VBUS=%u rate=%lu Hz",
                           usb_state.high_speed ? "high-speed" : "full-speed",
                           unsigned(usb_state.configured), unsigned(usb_state.alternate),
                           unsigned(usb_state.suspended), unsigned(usb_state.vbus),
                           static_cast<unsigned long>(usb_state.rate));
            previous_usb = usb_state;
        }
        const auto* phase = playback.phase_name();
        if (phase != previous_phase) {
            logging::write(logging::Level::debug, "playback", "%s", phase);
            previous_phase = phase;
        }
        if (playback.fault_count() != playback_faults) {
            playback_faults = playback.fault_count();
            logging::write(logging::Level::error, "playback", "%s", playback.fault_reason());
        }
        if (const auto count = counters.stream_faults; count != stream_faults) {
            stream_faults = count;
            logging::write(logging::Level::error, "audio", "Stream faults=%lu (%s)",
                           static_cast<unsigned long>(count), board.fault_cause());
            const auto timing = board.audio_timing();
            logging::write(logging::Level::error, "audio", logging::audio_timing_format,
                           timing.packets, timing.intervals, timing.received, timing.requested,
                           timing.missing, timing.max_rearm_cycles, timing.max_refill_cycles);
        }
        if (const auto count = counters.led_errors; count != led_errors) {
            led_errors = count;
            logging::write(logging::Level::warning, "led", "DMA faults=%lu", static_cast<unsigned long>(count));
        }
        const auto frame = display.update(now, state.link, button, volume.attenuation(), state.muted, state.peak,
                                          state.activity || plug_changed);
        leds.service(frame, refresh, state.link != DisplayLink::streaming && frame == LedFrame{});
        hid_control.service(refresh ? &frame : nullptr);
        console.service(Board::milliseconds());
        // Don't spend the next USB interval asleep with PCM queued for analysis.
        if (!analysis::capture.front()) {
            __WFI();
        }
    }
}
