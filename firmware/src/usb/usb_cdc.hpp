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

#include "common/byte_queue.hpp"
#include "cdc_acm.hpp"

#include "usb_device_config.h"
#include "usb.h"
#include "usb_device.h"

namespace mizunagi {

class CdcAcm {
public:
    struct Session {
        std::uint32_t generation;
        bool open;
    };

    // USB IRQ, except VBUS invalidation, which shares the audio VBUS critical section.
    usb_status_t start(usb_device_handle handle, bool high_speed);
    void stop();
    void bus_reset();
    void invalidate();
    void service(bool active);
    bool valid_write(const usb_setup_struct_t& setup) const;
    usb_status_t control(const usb_setup_struct_t& setup, std::uint32_t& length, std::uint8_t*& buffer);
    usb_status_t endpoint_halt(std::uint8_t endpoint, bool halted);

    // Foreground. A generation check prevents replies from crossing a port reopen.
    Session session() const;
    bool read(std::uint32_t generation, char& byte);
    bool reply(std::uint32_t generation, std::span<const char> line);
    void mirror(std::span<const char> line);
    bool replies_idle(std::uint32_t generation) const;

private:
    enum class Tx { none, reply, log };

    static usb_status_t out_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void*);
    static usb_status_t in_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void*);
    static usb_status_t notification_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void*);
    void flush();
    void send();
    void notify();
    cdc::Request request(const usb_setup_struct_t& setup) const;
    bool open() const { return active_ && control_.dtr && !flush_pending_; }

    usb_device_handle handle_{};
    cdc::Control control_{{}, false};
    ByteQueue<1024> received_;
    ByteQueue<1024> replies_;
    ByteQueue<1024> logs_;
    std::uint32_t generation_{};
    unsigned halted_{};
    Tx partial_line_{};
    Tx in_progress_{};
    bool high_speed_{};
    bool active_{};
    bool flush_pending_{};
    bool out_pending_{};
    bool notification_pending_{};
    bool notification_dirty_{};
};

} // namespace mizunagi
