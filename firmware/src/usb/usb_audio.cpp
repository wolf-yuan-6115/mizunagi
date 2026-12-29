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

#include "usb_audio.hpp"
#include "controls/controls.hpp"

#include "fsl_clock.h"
#include "usb_device_ch9.h"
#include "usb_device_dci.h"
#include "usb_phy.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace mizunagi {
namespace {

constexpr unsigned request_current = 1;
constexpr unsigned request_range = 2;
constexpr unsigned sample_frequency = 1;
constexpr unsigned clock_validity = 2;
constexpr unsigned feature_mute = 1;
constexpr unsigned feature_volume = 2;
constexpr unsigned feedback_interval = 4; // One IN packet per 8 microframes.
constexpr auto otg_status_flags = USB_OTGSC_IDIS_MASK | USB_OTGSC_AVVIS_MASK | USB_OTGSC_ASVIS_MASK |
    USB_OTGSC_BSVIS_MASK | USB_OTGSC_BSEIS_MASK | USB_OTGSC_STATUS_1MS_MASK | USB_OTGSC_DPIS_MASK;

void arm_vbus_latch()
{
    // Writing zero to each W1C status bit preserves pending events, including SDK detach.
    USB->OTGSC = (USB->OTGSC & ~otg_status_flags) | USB_OTGSC_AVVIE_MASK;
}

struct DmaBuffer {
    alignas(32) std::array<std::uint8_t, max_packet_bytes> out[2];
    alignas(32) std::array<std::uint8_t, uac::high_speed_bytes> setup_data;
    alignas(32) hid::Report input;
    alignas(32) std::array<std::uint8_t, 4> feedback;
    alignas(32) std::array<std::uint8_t, uac::status_bytes> status;
};

__attribute__((section(".dma"))) DmaBuffer dma;
static_assert(sizeof(dma.setup_data) >= 98 && sizeof(dma.setup_data) >= hid::report_descriptor.size());
usb_setup_struct_t setup_packet;
UsbAudio* usb_instance;

constexpr const Rate* initial_rate(std::uint8_t mask)
{
    if ((mask & 2) != 0) {
        return find_rate(48000);
    }
    for (const auto& rate : rates) {
        if (uac::rate_enabled(rate, mask)) {
            return &rate;
        }
    }
    return &rates[1];
}

constexpr unsigned control_entity(const usb_setup_struct_t& request) { return request.wIndex >> 8; }
constexpr unsigned selector(const usb_setup_struct_t& request) { return request.wValue >> 8; }

constexpr bool addressed_to_audio_control(const usb_setup_struct_t& request, bool direction_in)
{
    return request.bmRequestType == (direction_in ? 0xa1 : 0x21) &&
           (request.wIndex & 0xff) == uac::ac_interface && (request.wValue & 0xff) == 0;
}

usb_status_t callback(usb_device_handle handle, std::uint32_t event, void*)
{
    return usb_instance->event(handle, event);
}

} // namespace

#if MIZUNAGI_USB_CDC
CdcAcm UsbAudio::cdc_;
#endif

UsbAudio::UsbAudio(Board& board, Volume& volume, uac::Identity identity, std::uint8_t rate_mask)
    : board_(board), volume_(volume), descriptors_(identity), rate_mask_(rate_mask), rate_(initial_rate(rate_mask))
{
    change_stream();
}

__attribute__((section(".foreground"))) bool UsbAudio::start()
{
    usb_instance = this;
    usb_phy_config_struct_t calibration{0x0c, 0x06, 0x06};
    if (!CLOCK_EnableUsbhs0PhyPllClock(kCLOCK_Usbphy480M, 480000000) ||
        !CLOCK_EnableUsbhs0Clock(kCLOCK_Usb480M, 480000000) ||
        USB_EhciPhyInit(kUSB_ControllerEhci0, 24000000, &calibration) != kStatus_USB_Success) {
        return false;
    }

    USB_ANALOG->INSTANCE[0].VBUS_DETECT_SET = USB_ANALOG_VBUS_DETECT_VBUSVALID_PWRUP_CMPS_MASK;
    vbus_ = Board::vbus_valid();
    if (USB_DeviceInit(kUSB_ControllerEhci0, callback, &handle_) != kStatus_USB_Success) {
        return false;
    }
    arm_vbus_latch();
    NVIC_SetPriority(USB_OTG1_IRQn, 2);
    NVIC_EnableIRQ(USB_OTG1_IRQn);
    return USB_DeviceRun(handle_) == kStatus_USB_Success;
}

hid::Mailbox UsbAudio::mailbox;

bool UsbAudio::send_input(const hid::Report& report, unsigned generation)
{
    InterruptGuard guard;
    if (input_pending_ || !configured_ || !vbus_ || suspended_ || resetting_ ||
        mailbox.generation() != generation) return false;
    dma.input = report;
    input_pending_ = USB_DeviceSendRequest(handle_, hid::in_endpoint, dma.input.data(),
                                           dma.input.size()) == kStatus_USB_Success;
    return input_pending_;
}

void UsbAudio::cancel_input()
{
    InterruptGuard guard;
    if (input_pending_ && USB_DeviceCancel(handle_, hid::in_endpoint) == kStatus_USB_Success)
        input_pending_ = false;
}

usb_status_t UsbAudio::input_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t* message,
                                  void* context)
{
    auto& self = *static_cast<UsbAudio*>(context);
    if (self.input_pending_ && message->length == hid::report_bytes)
        self.deliveries_ = self.deliveries_ + 1;
    self.input_pending_ = false;
    return kStatus_USB_Success;
}

void UsbAudio::detach_for_reset()
{
    NVIC_DisableIRQ(USB_OTG1_IRQn);
    USB_DeviceStop(handle_);
    NVIC_ClearPendingIRQ(USB_OTG1_IRQn);
}

void UsbAudio::irq()
{
    irq_start_ = DWT->CYCCNT;
    const auto otg = USB->OTGSC;
    const bool latched = (otg & USB_OTGSC_AVVIS_MASK) != 0;
    apply_vbus(Board::vbus_valid(), latched);
    if (latched) {
        USB->OTGSC = (otg & ~otg_status_flags) | USB_OTGSC_AVVIS_MASK;
        counters.vbus_edges = counters.vbus_edges + 1;
    }
    const auto status = USB->USBSTS;
    if (status & USB_USBSTS_URI_MASK) {
        resetting_ = true;
        mailbox.reset();
        input_pending_ = false;
        board_.unsafe_stop();
    }
    if (status & USB_USBSTS_UEI_MASK) {
        counters.usb_transfer_errors = counters.usb_transfer_errors + 1;
    }
    USB_DeviceEhciIsrFunction(handle_);
    if (alternate_ && !suspended_ && !resetting_) {
        arm_out();
        arm_feedback();
    }
    send_volume_notification();
#if MIZUNAGI_USB_CDC
    cdc_.service(configured_ && vbus_ && !suspended_ && !resetting_);
#endif
}

void UsbAudio::apply_vbus(bool valid, bool latched)
{
    const bool starting = board_.converter_starting() && configured_ && alternate_ && !suspended_ && !resetting_;
    const auto event = vbus_filter_.sample(Board::milliseconds(), starting, vbus_, valid, latched);
    if (event == VbusEvent::ignored_dip) {
        counters.ignored_dips = counters.ignored_dips + 1;
        return;
    }
    if (event == VbusEvent::interrupted) {
        counters.vbus_interruptions = counters.vbus_interruptions + 1;
        board_.unsafe_stop();
        display_interrupted_ = true;
        mailbox.reset();
        cancel_input();
#if MIZUNAGI_USB_CDC
        cdc_.invalidate();
#endif
    }
    if (event != VbusEvent::unchanged) {
        vbus_ = valid;
        change_stream();
#if MIZUNAGI_USB_CDC
        NVIC_SetPendingIRQ(USB_OTG1_IRQn);
#endif
    }
}

void UsbAudio::sample_vbus()
{
    InterruptGuard guard;
    apply_vbus(Board::vbus_valid());
}

UsbDisplayState UsbAudio::display_state(bool refresh)
{
    InterruptGuard guard;
    const bool available = high_speed_ && configured_ && vbus_ && !suspended_ && !resetting_ && !display_interrupted_;
    const auto link = available ? (alternate_ ? DisplayLink::streaming : DisplayLink::idle) : DisplayLink::off;
    display_interrupted_ = false;
    return {link, volume_.muted(), meter_.sample(refresh), std::exchange(display_activity_, false)};
}

__attribute__((section(".foreground"))) PlaybackRequest UsbAudio::request() const
{
    InterruptGuard guard;
    const bool stream = high_speed_ && configured_ && vbus_ && !suspended_ && !resetting_ && alternate_;
    return {stream ? rate_ : nullptr, session_, board_.stop_sequence(), board_.interlock(), board_.jack_confirmed(),
            uac::bit_depth(alternate_)};
}

UsbState UsbAudio::state() const
{
    InterruptGuard guard;
    return {high_speed_, configured_, suspended_, vbus_, alternate_, rate_->hz};
}

void UsbAudio::local_volume_changed()
{
    volume_changed_.store(true, std::memory_order_release);
    NVIC_SetPendingIRQ(USB_OTG1_IRQn);
}

void UsbAudio::change_stream()
{
    vbus_filter_ = {};
    ++session_;
    display_activity_ = true;
    meter_.reset();
    feedback_.reset(*rate_);
    feedback_value_ = Feedback::nominal(rate_->hz);
    measuring_ = false;
    board_.revoke_amp_permission();
}

usb_status_t UsbAudio::event(usb_device_handle handle, std::uint32_t event)
{
    switch (event) {
    case kUSB_DeviceEventBusReset: {
        mailbox.reset();
        input_pending_ = false;
        counters.usb_resets = counters.usb_resets + 1;
        board_.unsafe_stop();
#if MIZUNAGI_USB_CDC
        cdc_.bus_reset();
#endif
        arm_vbus_latch();
        configured_ = suspended_ = resetting_ = false;
        alternate_ = 0;
        display_interrupted_ = true;
        out_pending_ = feedback_pending_ = status_pending_ = false;
        next_out_ = 0;
        volume_changed_.store(false, std::memory_order_relaxed);
        rate_ = initial_rate(rate_mask_);
        change_stream();
        USB->USBINTR = USB->USBINTR & ~USB_USBINTR_SRE_MASK;
        std::uint8_t speed = USB_SPEED_FULL;
        USB_DeviceGetStatus(handle, kUSB_DeviceStatusSpeed, &speed);
        high_speed_ = speed == USB_SPEED_HIGH;
        return USB_DeviceControlPipeInit(handle);
    }
    case kUSB_DeviceEventSuspend:
        if (!suspended_) {
            suspended_ = true;
            mailbox.reset();
            cancel_input();
            board_.unsafe_stop();
            change_stream();
            return USB_DeviceSetStatus(handle, kUSB_DeviceStatusBusSuspend, nullptr);
        }
        break;
    case kUSB_DeviceEventResume:
        counters.usb_resumes = counters.usb_resumes + 1;
        suspended_ = false;
        display_interrupted_ = true;
        arm_vbus_latch();
        change_stream();
        break;
    case kUSB_DeviceEventAttach:
        // The SDK can report attach after a B-session transition has already recovered.
        apply_vbus(Board::vbus_valid(), vbus_);
        break;
    case kUSB_DeviceEventDetach:
        board_.unsafe_stop();
        configure(0);
        break;
    case kUSB_DeviceEventSOF:
        if (alternate_ && !suspended_) {
            measure_feedback();
        }
        break;
    default:
        break;
    }
    return kStatus_USB_Success;
}

usb_status_t UsbAudio::init_endpoint(std::uint8_t address, unsigned bytes, unsigned type, unsigned interval,
                                     usb_device_endpoint_callback_t completion)
{
    usb_device_endpoint_init_struct_t ep{};
    ep.endpointAddress = address;
    ep.maxPacketSize = bytes;
    ep.transferType = type;
    ep.interval = interval;
    usb_device_endpoint_callback_struct_t handler{};
    handler.callbackFn = completion;
    handler.callbackParam = this;
    return USB_DeviceInitEndpoint(handle_, &ep, &handler);
}

usb_status_t UsbAudio::configure(unsigned config)
{
    if (config > 1) {
        return kStatus_USB_InvalidRequest;
    }
    mailbox.reset();
    if (configured_) {
        cancel_input();
        board_.unsafe_stop();
        close_stream();
        configured_ = false;
#if MIZUNAGI_USB_CDC
        cdc_.stop();
#endif
        if (high_speed_) {
            USB_DeviceDeinitEndpoint(handle_, uac::status_endpoint);
        }
        USB_DeviceDeinitEndpoint(handle_, hid::in_endpoint);
    }
    status_pending_ = false;
    volume_changed_.store(false, std::memory_order_relaxed);
    if (config == 1) {
        const auto result = init_endpoint(hid::in_endpoint, hid::report_bytes, USB_ENDPOINT_INTERRUPT,
                                          hid::interval(high_speed_), input_done);
        if (result != kStatus_USB_Success) {
            return result;
        }
    }
    if (config == 1 && high_speed_) {
        const auto result = init_endpoint(uac::status_endpoint, uac::status_bytes, USB_ENDPOINT_INTERRUPT, 4,
                                          status_done);
        if (result != kStatus_USB_Success) {
            USB_DeviceDeinitEndpoint(handle_, hid::in_endpoint);
            return result;
        }
    }
#if MIZUNAGI_USB_CDC
    if (config == 1) {
        const auto result = cdc_.start(handle_, high_speed_);
        if (result != kStatus_USB_Success) {
            if (high_speed_) {
                USB_DeviceDeinitEndpoint(handle_, uac::status_endpoint);
            }
            USB_DeviceDeinitEndpoint(handle_, hid::in_endpoint);
            return result;
        }
    }
#endif
    configured_ = config == 1;
    display_activity_ = true;
    return kStatus_USB_Success;
}

void UsbAudio::close_stream()
{
    if (alternate_) {
        alternate_ = 0;
        board_.silence();
        change_stream();
        USB->USBINTR = USB->USBINTR & ~USB_USBINTR_SRE_MASK;
        USB_DeviceDeinitEndpoint(handle_, uac::out_endpoint);
        USB_DeviceDeinitEndpoint(handle_, uac::feedback_endpoint);
        out_pending_ = feedback_pending_ = false;
    }
}

usb_status_t UsbAudio::set_interface(unsigned interface, unsigned alt)
{
    if (!configured_ || alt >= uac::subslot_bytes.size()) {
        return kStatus_USB_InvalidRequest;
    }
    if (interface == uac::ac_interface || interface == hid::interface_number(high_speed_)) {
        return alt == 0 ? kStatus_USB_Success : kStatus_USB_InvalidRequest;
    }
#if MIZUNAGI_USB_CDC
    if (interface == cdc::control_interface(high_speed_) || interface == cdc::data_interface(high_speed_)) {
        return alt == 0 ? kStatus_USB_Success : kStatus_USB_InvalidRequest;
    }
#endif
    if (!high_speed_ || interface != uac::as_interface) {
        return kStatus_USB_InvalidRequest;
    }

    close_stream();
    if (alt == 0) {
        display_activity_ = true;
        return kStatus_USB_Success;
    }
    auto result = init_endpoint(uac::out_endpoint, uac::endpoint_bytes(alt), USB_ENDPOINT_ISOCHRONOUS, 1, out_done);
    if (result != kStatus_USB_Success) {
        return result;
    }
    result = init_endpoint(uac::feedback_endpoint, 4, USB_ENDPOINT_ISOCHRONOUS, feedback_interval, feedback_done);
    if (result != kStatus_USB_Success) {
        USB_DeviceDeinitEndpoint(handle_, uac::out_endpoint);
        return result;
    }

    alternate_ = alt;
    change_stream();
    next_out_ = 0;
    arm_out();
    arm_feedback();
    if (!out_pending_ || !feedback_pending_) {
        close_stream();
        return kStatus_USB_InvalidRequest;
    }
    USB->USBINTR = USB->USBINTR | USB_USBINTR_SRE_MASK;
    return kStatus_USB_Success;
}

bool UsbAudio::get_interface(unsigned interface, std::uint8_t& alt) const
{
    if (!configured_) {
        return false;
    }
    if (interface == uac::ac_interface || interface == hid::interface_number(high_speed_)) {
        alt = 0;
        return true;
    }
    if (interface == uac::as_interface && high_speed_) {
        alt = alternate_;
        return true;
    }
#if MIZUNAGI_USB_CDC
    if (interface == cdc::control_interface(high_speed_) || interface == cdc::data_interface(high_speed_)) {
        alt = 0;
        return true;
    }
#endif
    return false;
}

std::span<const std::uint8_t> UsbAudio::descriptor(const usb_setup_struct_t& setup) const
{
    const unsigned type = setup.wValue >> 8;
    const unsigned index = setup.wValue & 0xff;
    if (setup.bmRequestType == 0x81 && index == 0 && setup.wIndex == hid::interface_number(high_speed_)) {
        switch (type) {
        case 0x21: return hid::class_descriptor;
        case 0x22: return hid::report_descriptor;
        default: return {};
        }
    }
    if (setup.bmRequestType != 0x80) {
        return {};
    }
    if (type == 3) {
        return descriptors_.string(index, setup.wIndex);
    }
    if (index == 0 && setup.wIndex == 0) {
        switch (type) {
        case 1: return descriptors_.device;
        case 2: return descriptors_.configuration(high_speed_, false);
        case 6: return descriptors_.qualifier;
        case 7: return descriptors_.configuration(high_speed_, true);
        }
    }
    return {};
}

hid::Request UsbAudio::hid_request(const usb_setup_struct_t& setup) const
{
    if (!configured_ || !vbus_ || suspended_ || resetting_ || setup.wIndex != hid::interface_number(high_speed_)) {
        return hid::Request::invalid;
    }
    return hid::request(setup.bmRequestType, setup.bRequest, setup.wValue, setup.wLength);
}

bool UsbAudio::valid_write(const usb_setup_struct_t& setup) const
{
    if (hid_request(setup) == hid::Request::set_command || hid_request(setup) == hid::Request::set_feature) {
        return true;
    }
    if (!configured_ || !high_speed_ || !addressed_to_audio_control(setup, false) ||
        setup.bRequest != request_current) {
        return false;
    }
    if (control_entity(setup) == uac::clock_id) {
        return selector(setup) == sample_frequency && setup.wLength == 4;
    }
    if (control_entity(setup) == uac::feature_id) {
        return (selector(setup) == feature_volume && setup.wLength == 2) ||
               (selector(setup) == feature_mute && setup.wLength == 1);
    }
    return false;
}

bool UsbAudio::write_control(const usb_setup_struct_t& setup, std::span<const std::uint8_t> data)
{
    if (data.size() != setup.wLength) {
        return false;
    }
    switch (hid_request(setup)) {
    case hid::Request::set_feature:
        return mailbox.submit(data, Board::milliseconds());
    case hid::Request::set_command:
        if (!hid_commands_.accept(data)) {
            return false;
        }
        board_.unsafe_stop();
        return true;
    case hid::Request::set_idle:
        return true;
    default:
        break;
    }
    if (!valid_write(setup)) {
        return false;
    }
    const auto value = uac::decode(data);
    if (control_entity(setup) == uac::clock_id) {
        const auto* selected = find_rate(value);
        if (!selected || !uac::rate_enabled(*selected, rate_mask_)) {
            return false;
        }
        if (selected != rate_) {
            rate_ = selected;
            change_stream();
        }
    } else if (selector(setup) == feature_volume) {
        volume_.set_usb_volume(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(value)));
    } else {
        if (value > 1) {
            return false;
        }
        const bool muted = value == 1;
        if (muted != volume_.muted()) {
            meter_.reset();
            volume_.set_mute(muted);
        }
    }
    display_activity_ = true;
    return true;
}

std::size_t UsbAudio::read_control(const usb_setup_struct_t& setup, std::span<std::uint8_t, 98> buffer) const
{
    switch (hid_request(setup)) {
    case hid::Request::get_command:
        buffer[0] = hid::command_report_id;
        buffer[1] = 0;
        return hid::reset_bytes;
    case hid::Request::get_feature:
        std::ranges::copy(mailbox.response(), buffer.begin());
        return hid::report_bytes;
    case hid::Request::get_input:
        std::fill_n(buffer.begin(), hid::report_bytes, 0);
        buffer[0] = setup.wValue & 0xff;
        return hid::report_bytes;
    case hid::Request::get_idle:
        buffer[0] = 0;
        return 1;
    default:
        break;
    }
    if (!configured_ || !high_speed_ || !addressed_to_audio_control(setup, true)) {
        return 0;
    }
    if (control_entity(setup) == uac::clock_id) {
        if (selector(setup) == sample_frequency) {
            if (setup.bRequest == request_range) {
                return uac::clock_range(rate_mask_, buffer);
            }
            if (setup.bRequest == request_current) {
                uac::encode(buffer.first(4), rate_->hz);
                return 4;
            }
        }
        if (selector(setup) == clock_validity && setup.bRequest == request_current) {
            buffer[0] = 1;
            return 1;
        }
    }
    if (control_entity(setup) == uac::feature_id) {
        if (selector(setup) == feature_mute && setup.bRequest == request_current) {
            buffer[0] = volume_.muted();
            return 1;
        }
        if (selector(setup) == feature_volume) {
            if (setup.bRequest == request_current) {
                uac::encode(buffer.first(2), static_cast<std::uint16_t>(volume_.usb_volume()));
                return 2;
            }
            if (setup.bRequest == request_range) {
                uac::encode(buffer.first(2), 1);
                uac::encode(buffer.subspan(2, 2), static_cast<std::uint16_t>(-255 * db_step));
                uac::encode(buffer.subspan(4, 2), static_cast<std::uint16_t>(volume_.usb_maximum()));
                uac::encode(buffer.subspan(6, 2), db_step);
                return 8;
            }
        }
    }
    return 0;
}

void UsbAudio::arm_out()
{
    if (!out_pending_) {
        auto& buffer = dma.out[next_out_];
        out_pending_ = USB_DeviceRecvRequest(handle_, uac::out_endpoint, buffer.data(),
                                             uac::endpoint_bytes(alternate_)) == kStatus_USB_Success;
        if (out_pending_) {
            next_out_ ^= 1;
        } else {
            counters.usb_transfer_errors = counters.usb_transfer_errors + 1;
        }
    }
}

usb_status_t UsbAudio::out_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t* message, void* context)
{
    auto& self = *static_cast<UsbAudio*>(context);
    self.out_pending_ = false;
    if (self.alternate_ && !self.suspended_ && !self.resetting_ && message->length != USB_CANCELLED_TRANSFER_LENGTH) {
        self.arm_out();
        const auto rearm_cycles = DWT->CYCCNT - self.irq_start_;
        std::span<const std::byte> packet;
        if (message->length && message->buffer) {
            packet = uac::unpack_pcm(std::span<std::uint8_t, max_packet_bytes>{message->buffer, max_packet_bytes},
                                     message->length, *self.rate_, self.alternate_);
        }
        if (!packet.empty()) {
            counters.usb_packets = counters.usb_packets + 1;
            if (self.vbus_) {
                self.board_.receive(self.session_, packet, rearm_cycles);
                if (!self.volume_.muted()) {
                    self.meter_.add(packet);
                }
            }
        } else if (message->length != 0) {
            counters.malformed_packets = counters.malformed_packets + 1;
        }
    }
    return kStatus_USB_Success;
}

void UsbAudio::measure_feedback()
{
    if (const auto position = board_.dma_position(session_)) {
        std::uint32_t frame{};
        if (USB_DeviceGetStatus(handle_, kUSB_DeviceStatusGetCurrentFrameCount, &frame) == kStatus_USB_Success) {
            measuring_ = true;
            feedback_value_ = feedback_.sample(frame, *position, board_.queued_frames());
        }
    } else if (measuring_) {
        feedback_.reset(*rate_);
        feedback_value_ = Feedback::nominal(rate_->hz);
        measuring_ = false;
    }
}

void UsbAudio::arm_feedback()
{
    if (!feedback_pending_) {
        uac::encode(dma.feedback, feedback_value_);
        feedback_pending_ = USB_DeviceSendRequest(handle_, uac::feedback_endpoint, dma.feedback.data(),
                                                  dma.feedback.size()) == kStatus_USB_Success;
        if (!feedback_pending_) {
            counters.usb_transfer_errors = counters.usb_transfer_errors + 1;
        }
    }
}

usb_status_t UsbAudio::feedback_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void* context)
{
    static_cast<UsbAudio*>(context)->feedback_pending_ = false;
    return kStatus_USB_Success;
}

void UsbAudio::send_volume_notification()
{
    if (high_speed_ && configured_ && vbus_ && !suspended_ && !resetting_ && !status_pending_ &&
        volume_changed_.exchange(false, std::memory_order_acq_rel)) {
        dma.status = {0, request_current, 0, feature_volume, uac::ac_interface, uac::feature_id};
        status_pending_ = USB_DeviceSendRequest(handle_, uac::status_endpoint, dma.status.data(),
                                               dma.status.size()) == kStatus_USB_Success;
        if (!status_pending_) {
            volume_changed_.store(true, std::memory_order_release);
        }
    }
}

usb_status_t UsbAudio::status_done(usb_device_handle, usb_device_endpoint_callback_message_struct_t*, void* context)
{
    static_cast<UsbAudio*>(context)->status_pending_ = false;
    return kStatus_USB_Success;
}

extern "C" void USB_OTG1_IRQHandler() { usb_instance->irq(); }

extern "C" usb_status_t USB_DeviceGetSetupBuffer(usb_device_handle, usb_setup_struct_t** setup)
{
    *setup = &setup_packet;
    return kStatus_USB_Success;
}

extern "C" usb_status_t USB_DeviceGetDescriptor(usb_device_handle, usb_setup_struct_t* setup,
                                                std::uint32_t* length, std::uint8_t** buffer)
{
    const auto descriptor = usb_instance->descriptor(*setup);
    if (descriptor.empty()) {
        return kStatus_USB_InvalidRequest;
    }
    std::ranges::copy(descriptor, dma.setup_data.begin());
    *length = descriptor.size();
    *buffer = dma.setup_data.data();
    return kStatus_USB_Success;
}

extern "C" usb_status_t USB_DeviceGetClassReceiveBuffer(usb_device_handle, usb_setup_struct_t* setup,
                                                        std::uint32_t* length, std::uint8_t** buffer)
{
    if (!usb_instance->valid_write(*setup)
#if MIZUNAGI_USB_CDC
        && !UsbAudio::cdc().valid_write(*setup)
#endif
    ) {
        return kStatus_USB_InvalidRequest;
    }
    *length = setup->wLength;
    *buffer = dma.setup_data.data();
    return kStatus_USB_Success;
}

extern "C" usb_status_t USB_DeviceProcessClassRequest(usb_device_handle, usb_setup_struct_t* setup,
                                                      std::uint32_t* length, std::uint8_t** buffer)
{
#if MIZUNAGI_USB_CDC
    const bool in = (setup->bmRequestType & 0x80) != 0;
    auto* cdc_buffer = in ? dma.setup_data.data() : *buffer;
    if (UsbAudio::cdc().control(*setup, *length, cdc_buffer) == kStatus_USB_Success) {
        *buffer = cdc_buffer;
        return kStatus_USB_Success;
    }
#endif
    if ((setup->bmRequestType & 0x80) == 0) {
        return usb_instance->write_control(*setup, {*buffer, *length}) ?
            kStatus_USB_Success : kStatus_USB_InvalidRequest;
    }
    *length = usb_instance->read_control(*setup, std::span{dma.setup_data}.first<98>());
    *buffer = dma.setup_data.data();
    return *length ? kStatus_USB_Success : kStatus_USB_InvalidRequest;
}

extern "C" usb_status_t USB_DeviceSetConfigure(usb_device_handle, std::uint8_t config)
{
    return usb_instance->configure(config);
}

extern "C" usb_status_t USB_DeviceGetConfigure(usb_device_handle, std::uint8_t* config)
{
    *config = usb_instance->configuration();
    return kStatus_USB_Success;
}

extern "C" usb_status_t USB_DeviceSetInterface(usb_device_handle, std::uint8_t interface, std::uint8_t alt)
{
    return usb_instance->set_interface(interface, alt);
}

extern "C" usb_status_t USB_DeviceGetInterface(usb_device_handle, std::uint8_t interface, std::uint8_t* alt)
{
    return usb_instance->get_interface(interface, *alt) ? kStatus_USB_Success : kStatus_USB_InvalidRequest;
}

extern "C" usb_status_t USB_DeviceConfigureRemoteWakeup(usb_device_handle, std::uint8_t)
{
    return kStatus_USB_InvalidRequest;
}

extern "C" usb_status_t USB_DeviceConfigureEndpointStatus(usb_device_handle handle, std::uint8_t ep, std::uint8_t state)
{
    if ((ep == uac::status_endpoint || ep == hid::in_endpoint) && usb_instance->configuration() == 1) {
        return state ? USB_DeviceStallEndpoint(handle, ep) : USB_DeviceUnstallEndpoint(handle, ep);
    }
#if MIZUNAGI_USB_CDC
    return UsbAudio::cdc().endpoint_halt(ep, state != 0);
#else
    return kStatus_USB_InvalidRequest;
#endif
}

} // namespace mizunagi
