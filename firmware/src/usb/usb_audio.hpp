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

#include "board/board.hpp"
#include "descriptors.hpp"
#include "usb_device_config.h"
#include "usb_vbus.hpp"
#include "usb.h"
#include "usb_device.h"

#if MIZUNAGI_USB_CDC
#include "usb_cdc.hpp"
#endif

namespace mizunagi {

struct UsbDisplayState {
    DisplayLink link;
    bool muted;
    std::uint32_t peak;
    bool activity;
};

struct UsbState {
    bool high_speed;
    bool configured;
    bool suspended;
    bool vbus;
    std::uint8_t alternate;
    std::uint32_t rate;

    bool operator==(const UsbState&) const = default;
};

class UsbAudio {
public:
    UsbAudio(Board& board, Volume& volume, uac::Identity identity, std::uint8_t rate_mask);

    bool start();
    void detach_for_reset();
    bool request_serial_reboot() { return hid_commands_.request_reset(ResetTarget::application); }
    ResetTarget pending_reset() const { return hid_commands_.pending_reset(); }
    static hid::Mailbox mailbox;
    bool send_input(const hid::Report& report, unsigned generation);
    void cancel_input();
    bool input_pending() const { return input_pending_; }
    unsigned deliveries() const { return deliveries_; }
    void irq();
    void sample_vbus();
    UsbDisplayState display_state(bool refresh);
    PlaybackRequest request() const;
    UsbState state() const;
#if MIZUNAGI_USB_CDC
    static CdcAcm& cdc() { return cdc_; }
#endif
    void local_volume_changed();
    bool muted() const { return volume_.muted(); }
    unsigned attenuation() const { return volume_.attenuation(); }

    usb_status_t event(usb_device_handle handle, std::uint32_t event);
    usb_status_t configure(unsigned config);
    usb_status_t set_interface(unsigned interface, unsigned alt);
    bool get_interface(unsigned interface, std::uint8_t& alt) const;
    std::uint8_t configuration() const { return configured_; }
    std::span<const std::uint8_t> descriptor(const usb_setup_struct_t& setup) const;
    bool valid_write(const usb_setup_struct_t& setup) const;
    bool write_control(const usb_setup_struct_t& setup, std::span<const std::uint8_t> data);
    std::size_t read_control(const usb_setup_struct_t& setup, std::span<std::uint8_t, 98> buffer) const;

private:
#if MIZUNAGI_USB_CDC
    static CdcAcm cdc_;
#endif
    static usb_status_t input_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void*);
    volatile bool input_pending_{};
    volatile unsigned deliveries_{};
    static usb_status_t out_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void*);
    static usb_status_t feedback_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void*);
    static usb_status_t status_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void*);
    usb_status_t init_endpoint(std::uint8_t address, unsigned bytes, unsigned type, unsigned interval,
                               usb_device_endpoint_callback_t callback);
    void close_stream();
    void change_stream();
    void measure_feedback();
    void arm_out();
    void arm_feedback();
    void send_volume_notification();
    void apply_vbus(bool valid, bool latched = false);
    hid::Request hid_request(const usb_setup_struct_t& setup) const;

    Board& board_;
    Volume& volume_;
    const uac::Descriptors descriptors_;
    std::uint8_t rate_mask_;
    const Rate* rate_;
    Feedback feedback_;
    StereoPeak meter_;
    hid::Commands hid_commands_;
    usb_device_handle handle_{};
    std::uint32_t session_{1};
    std::uint32_t feedback_value_{};
    std::uint32_t irq_start_{};
    std::atomic<bool> volume_changed_{};
    unsigned next_out_{};
    bool high_speed_{};
    bool resetting_{};
    bool configured_{};
    std::uint8_t alternate_{};
    bool suspended_{};
    VbusFilter vbus_filter_;
    bool vbus_{};
    bool display_interrupted_{};
    bool display_activity_{};
    bool measuring_{};
    bool out_pending_{};
    bool feedback_pending_{};
    bool status_pending_{};
};

} // namespace mizunagi
