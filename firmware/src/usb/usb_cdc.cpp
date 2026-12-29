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

#include "usb_cdc.hpp"

#include "board/board.hpp"
#include "usb_device_dci.h"

#include <algorithm>
#include <array>

namespace mizunagi {
namespace {

constexpr std::array endpoints{cdc::out_endpoint, cdc::in_endpoint, cdc::notification_endpoint};
constexpr unsigned out_pipe = 1, in_pipe = 2, notification_pipe = 4;

struct CdcDma {
    alignas(32) std::array<std::uint8_t, cdc::bulk_packet(true)> out;
    alignas(32) std::array<char, cdc::bulk_packet(true)> in;
    alignas(32) std::array<std::uint8_t, 10> notification;
};

__attribute__((section(".dma"))) CdcDma dma;

} // namespace

usb_status_t CdcAcm::start(usb_device_handle handle, bool high_speed)
{
    constexpr std::array<usb_device_endpoint_callback_t, endpoints.size()> callbacks{
        out_done, in_done, notification_done,
    };
    for (unsigned i = 0; i < endpoints.size(); ++i) {
        usb_device_endpoint_init_struct_t ep{};
        ep.endpointAddress = endpoints[i];
        ep.maxPacketSize = cdc::bulk_packet(high_speed);
        ep.transferType = USB_ENDPOINT_BULK;
        if (ep.endpointAddress == cdc::notification_endpoint) {
            ep.maxPacketSize = cdc::notification_packet;
            ep.transferType = USB_ENDPOINT_INTERRUPT;
            ep.interval = cdc::notification_interval(high_speed);
        }
        usb_device_endpoint_callback_struct_t callback{};
        callback.callbackFn = callbacks[i];
        callback.callbackParam = this;
        if (const auto status = USB_DeviceInitEndpoint(handle, &ep, &callback); status != kStatus_USB_Success) {
            while (i != 0) {
                USB_DeviceDeinitEndpoint(handle, endpoints[--i]);
            }
            return status;
        }
    }
    high_speed_ = high_speed;
    control_ = {};
    handle_ = handle;
    return kStatus_USB_Success;
}

void CdcAcm::stop()
{
    if (handle_) {
        for (auto ep : endpoints) {
            USB_DeviceDeinitEndpoint(handle_, ep);
        }
    }
    bus_reset();
}

void CdcAcm::bus_reset()
{
    handle_ = nullptr;
    control_ = {};
    halted_ = 0;
    invalidate();
    flush_pending_ = out_pending_ = notification_pending_ = notification_dirty_ = false;
    in_progress_ = Tx::none;
}

void CdcAcm::invalidate()
{
    active_ = false;
    ++generation_;
    received_.reset();
    replies_.reset();
    logs_.reset();
    partial_line_ = Tx::none;
    flush_pending_ = true;
}

void CdcAcm::flush()
{
    if (out_pending_ && USB_DeviceCancel(handle_, cdc::out_endpoint) == kStatus_USB_Success) {
        out_pending_ = false;
    }
    if (in_progress_ != Tx::none && USB_DeviceCancel(handle_, cdc::in_endpoint) == kStatus_USB_Success) {
        in_progress_ = Tx::none;
    }
    if (notification_pending_ && USB_DeviceCancel(handle_, cdc::notification_endpoint) == kStatus_USB_Success) {
        notification_pending_ = false;
    }
    flush_pending_ = out_pending_ || in_progress_ != Tx::none || notification_pending_;
    notification_dirty_ = true;
}

void CdcAcm::service(bool active)
{
    active_ = handle_ && active;
    if (!active_) {
        return;
    }
    if (flush_pending_) {
        flush();
        if (flush_pending_) {
            return;
        }
    }
    if (open()) {
        const auto packet = cdc::bulk_packet(high_speed_);
        if (!out_pending_ && !(halted_ & out_pipe) && received_.free() >= packet) {
            out_pending_ = USB_DeviceRecvRequest(handle_, cdc::out_endpoint, dma.out.data(), packet) ==
                kStatus_USB_Success;
        }
        if (in_progress_ == Tx::none && !(halted_ & in_pipe)) {
            send();
        }
    }
    if (notification_dirty_ && !notification_pending_ && !(halted_ & notification_pipe)) {
        notify();
    }
}

void CdcAcm::send()
{
    const auto source = partial_line_ != Tx::none ? partial_line_ : (replies_.empty() ? Tx::log : Tx::reply);
    auto& queue = source == Tx::reply ? replies_ : logs_;
    // Use short transfers so hosts can finish their reads without a separate ZLP.
    auto packet = std::span{dma.in}.first(cdc::bulk_packet(high_speed_) - 1);
    packet = packet.first(queue.peek(packet));
    if (packet.empty()) {
        return;
    }
    const auto newline = std::ranges::find(packet, '\n');
    const bool end_of_line = newline != packet.end();
    if (end_of_line) {
        packet = packet.first(newline - packet.begin() + 1);
    }
    auto* data = reinterpret_cast<std::uint8_t*>(packet.data());
    if (USB_DeviceSendRequest(handle_, cdc::in_endpoint, data, packet.size()) == kStatus_USB_Success) {
        queue.consume(packet.size());
        in_progress_ = source;
        partial_line_ = end_of_line ? Tx::none : source;
    }
}

void CdcAcm::notify()
{
    // SERIAL_STATE reports carrier and data-set-ready while the port is open.
    dma.notification = {0xa1, 0x20, 0, 0, cdc::control_interface(high_speed_), 0, 2, 0,
                        static_cast<std::uint8_t>(control_.dtr ? 3 : 0), 0};
    notification_pending_ = USB_DeviceSendRequest(handle_, cdc::notification_endpoint,
        dma.notification.data(), dma.notification.size()) == kStatus_USB_Success;
    notification_dirty_ = !notification_pending_;
}

cdc::Request CdcAcm::request(const usb_setup_struct_t& setup) const
{
    return handle_ ? cdc::request(high_speed_, setup.bmRequestType, setup.bRequest, setup.wValue,
                                 setup.wIndex, setup.wLength) : cdc::Request::invalid;
}

bool CdcAcm::valid_write(const usb_setup_struct_t& setup) const
{
    return request(setup) == cdc::Request::set_line_coding;
}

usb_status_t CdcAcm::control(const usb_setup_struct_t& setup, std::uint32_t& length, std::uint8_t*& buffer)
{
    switch (request(setup)) {
    case cdc::Request::set_line_coding:
        return buffer && control_.set_line_coding({buffer, length}) ? kStatus_USB_Success : kStatus_USB_InvalidRequest;
    case cdc::Request::get_line_coding:
        std::ranges::copy(control_.line_coding, buffer);
        length = control_.line_coding.size();
        return kStatus_USB_Success;
    case cdc::Request::set_control_line_state: {
        const bool dtr = (setup.wValue & 1) != 0;
        if (dtr != control_.dtr) {
            invalidate();
            control_.dtr = dtr;
        }
        length = 0;
        return kStatus_USB_Success;
    }
    case cdc::Request::invalid:
        return kStatus_USB_InvalidRequest;
    }
    return kStatus_USB_InvalidRequest;
}

usb_status_t CdcAcm::endpoint_halt(std::uint8_t endpoint, bool halted)
{
    const auto match = std::ranges::find(endpoints, endpoint);
    if (!handle_ || match == endpoints.end()) {
        return kStatus_USB_InvalidRequest;
    }
    const auto mask = 1u << (match - endpoints.begin());
    if (halted) {
        halted_ |= mask;
        return USB_DeviceStallEndpoint(handle_, endpoint);
    }
    halted_ &= ~mask;
    return USB_DeviceUnstallEndpoint(handle_, endpoint);
}

CdcAcm::Session CdcAcm::session() const
{
    InterruptGuard guard;
    return {generation_, open()};
}

bool CdcAcm::read(std::uint32_t generation, char& byte)
{
    InterruptGuard guard;
    if (generation != generation_ || !open() || !received_.pop(byte)) {
        return false;
    }
    if (!out_pending_ && !(halted_ & out_pipe) && received_.free() >= cdc::bulk_packet(high_speed_)) {
        NVIC_SetPendingIRQ(USB_OTG1_IRQn);
    }
    return true;
}

bool CdcAcm::reply(std::uint32_t generation, std::span<const char> line)
{
    InterruptGuard guard;
    if (generation != generation_ || !open() || !replies_.write(line)) {
        return false;
    }
    NVIC_SetPendingIRQ(USB_OTG1_IRQn);
    return true;
}

void CdcAcm::mirror(std::span<const char> line)
{
    InterruptGuard guard;
    if (open() && logs_.write(line)) {
        NVIC_SetPendingIRQ(USB_OTG1_IRQn);
    }
}

bool CdcAcm::replies_idle(std::uint32_t generation) const
{
    InterruptGuard guard;
    return generation != generation_ || (replies_.empty() && in_progress_ != Tx::reply);
}

usb_status_t CdcAcm::out_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t* message, void* context)
{
    auto& self = *static_cast<CdcAcm*>(context);
    self.out_pending_ = false;
    if (self.open() && message->buffer &&
        message->length <= cdc::bulk_packet(self.high_speed_)) {
        self.received_.write({reinterpret_cast<const char*>(message->buffer), message->length});
    }
    return kStatus_USB_Success;
}

usb_status_t CdcAcm::in_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void* context)
{
    static_cast<CdcAcm*>(context)->in_progress_ = Tx::none;
    return kStatus_USB_Success;
}

usb_status_t CdcAcm::notification_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void* context)
{
    static_cast<CdcAcm*>(context)->notification_pending_ = false;
    return kStatus_USB_Success;
}

} // namespace mizunagi
