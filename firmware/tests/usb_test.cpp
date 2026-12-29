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
#include "common/byte_queue.hpp"
#include "console/console_line.hpp"
#include "usb/capabilities.hpp"
#include "usb/descriptors.hpp"
#include "console/uart_rx.hpp"
#include "usb/usb_vbus.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <span>

namespace mizunagi::tests {
namespace {

void descriptor_test()
{
    uac::Descriptors descriptors({0x1209, 0x51ea, 499});
    assert(descriptors.device[8] == 9 && descriptors.device[9] == 0x12);
    assert(descriptors.device[10] == 0xea && descriptors.device[11] == 0x51);
    assert(descriptors.high_speed[8] == 250);
    for (const bool high_speed : {false, true}) {
        for (const bool other_speed : {false, true}) {
            const auto config = descriptors.configuration(high_speed, other_speed);
            assert(config.size() == uac::decode(config.subspan(2, 2)));
            assert(config[1] == (other_speed ? 7 : 2));
            const bool audio = high_speed != other_speed;
            assert(config[4] == (audio ? 3 : 2) + 2 * MIZUNAGI_USB_CDC);
            unsigned endpoint_count = 0;
            constexpr std::array widths{0u, 4u, 3u, 2u};
            unsigned alternates = 0, formats = 0, outputs = 0, feedbacks = 0;
            bool hid_interface = false;
            bool hid_class_descriptor = false;
            bool hid_endpoint = false;
#if MIZUNAGI_USB_CDC
            unsigned cdc_endpoints = 0;
            bool cdc_iad = false;
            bool cdc_union = false;
#endif
            for (unsigned offset = 0; offset < config.size();) {
                const auto length = config[offset];
                assert(length >= 2 && offset + length <= config.size());
                const auto descriptor = config.subspan(offset, length);
                if (descriptor[1] == 4 && descriptor[5] == 1 && descriptor[6] == 2) {
                    assert(descriptor[2] == uac::as_interface && descriptor[3] == alternates);
                    assert(descriptor[4] == (alternates ? 2 : 0));
                    ++alternates;
                }
                if (descriptor[1] == 5) {
                    ++endpoint_count;
                    if (descriptor[2] == uac::out_endpoint) {
                        assert(descriptor[3] == 5 && descriptor[6] == 1);
                        ++outputs;
                        assert(outputs == formats && outputs < widths.size());
                        assert(uac::decode(descriptor.subspan(4, 2)) == 49 * 2 * widths[outputs]);
                    }
                    if (descriptor[2] == uac::feedback_endpoint) {
                        ++feedbacks;
                        assert(feedbacks == outputs);
                        assert(descriptor[3] == 0x11 && descriptor[4] == 4 && descriptor[6] == 4);
                    }
                    if (descriptor[2] == hid::in_endpoint) {
                        assert(!hid_endpoint && descriptor[3] == 3);
                        assert(uac::decode(descriptor.subspan(4, 2)) == hid::report_bytes);
                        assert(descriptor[6] == (audio ? 5 : 8));
                        hid_endpoint = true;
                    }
#if MIZUNAGI_USB_CDC
                    if (descriptor[2] == cdc::out_endpoint || descriptor[2] == cdc::in_endpoint) {
                        assert(descriptor[3] == 2);
                        assert(uac::decode(descriptor.subspan(4, 2)) == cdc::bulk_packet(audio));
                        ++cdc_endpoints;
                    }
                    if (descriptor[2] == cdc::notification_endpoint) {
                        assert(descriptor[3] == 3 && descriptor[4] == cdc::notification_packet);
                        assert(descriptor[6] == cdc::notification_interval(audio));
                        ++cdc_endpoints;
                    }
#endif
                }
                if (length == 6 && descriptor[1] == 0x24 && descriptor[2] == 2) {
                    ++formats;
                    assert(formats + 1 == alternates && formats < widths.size());
                    assert(descriptor[3] == 1 && descriptor[4] == widths[formats]);
                    assert(descriptor[5] == widths[formats] * 8);
                }
                if (descriptor[1] == 4 && descriptor[5] == 3) {
                    assert(!hid_interface && descriptor[2] == config[4] - 1 && descriptor[3] == 0);
                    assert(descriptor[4] == 1 && descriptor[8] == hid::interface_string);
                    hid_interface = true;
                }
                if (descriptor[1] == 0x21) {
                    assert(!hid_class_descriptor && descriptor[6] == 0x22);
                    assert(uac::decode(descriptor.subspan(7, 2)) == hid::report_descriptor.size());
                    hid_class_descriptor = true;
                }
#if MIZUNAGI_USB_CDC
                if (descriptor[1] == 11 && descriptor[2] == cdc::control_interface(audio)) {
                    cdc_iad = descriptor[3] == 2 && descriptor[4] == 2 && descriptor[5] == 2;
                }
                if (length == 5 && descriptor[1] == 0x24 && descriptor[2] == 6) {
                    cdc_union = descriptor[3] == cdc::control_interface(audio) &&
                                descriptor[4] == cdc::data_interface(audio);
                }
#endif
                offset += length;
            }
            assert(alternates == (audio ? 4u : 0u) && formats == (audio ? 3u : 0u));
            assert(outputs == formats && feedbacks == formats);
            assert(endpoint_count == (audio ? 8u : 1u) + 3 * MIZUNAGI_USB_CDC);
            assert(hid_interface && hid_class_descriptor && hid_endpoint);
#if MIZUNAGI_USB_CDC
            assert(cdc_endpoints == 3 && cdc_iad && cdc_union);
#endif
        }
    }
    assert(uac::Descriptors::string(1, 0x409).size() == 18);
    assert(uac::Descriptors::string(1, 0x411).empty());
    assert(!uac::Descriptors::string(hid::interface_string, 0x409).empty());

    std::array<std::uint8_t, 98> range{};
    assert(uac::clock_range(0xff, range) == 98);
    assert(uac::decode(std::span{range}.first(2)) == 8);
    for (unsigned i = 0; i < rates.size(); ++i) {
        const auto triplet = std::span{range}.subspan(2 + 12 * i, 12);
        assert(uac::decode(triplet.first(4)) == rates[i].hz);
        assert(uac::decode(triplet.subspan(4, 4)) == rates[i].hz);
        assert(uac::decode(triplet.last(4)) == 0);
    }
    assert(uac::clock_range(0x80, range) == 14);
    assert(uac::decode(std::span{range}.subspan(2, 4)) == 384000);
}

void pcm_packet_test()
{
    uac::PcmDecoder decoder;
    std::array<std::uint8_t, max_packet_bytes + 8> storage{};
    auto buffer = std::span{storage};
    assert(uac::bit_depth(0) == 0);
    assert(decoder.unpack(buffer.first(8), rates.back(), 0).empty());
    assert(decoder.unpack(buffer.first(8), rates.back(), 4).empty());
    constexpr std::array samples{0x80000000u, 0x7fffffffu, 0u, 0xffffffffu, 0x12345678u, 0xfedcba98u};
    for (unsigned alt = 1; alt <= 3; ++alt) {
        const unsigned width = 5 - alt;
        const unsigned shift = 32 - width * 8;
        assert(uac::bit_depth(alt) == width * 8);
        for (const auto& rate : rates) {
            const unsigned max_frames = (rate.hz + 7999) / 8000 + 1;
            const unsigned limit = max_frames * 2 * width;
            assert(decoder.unpack(buffer.first(0), rate, alt).empty());
            assert(decoder.unpack(buffer.first(limit - 1), rate, alt).empty());
            assert(decoder.unpack(buffer.first(limit - width), rate, alt).empty());
            assert(decoder.unpack(buffer.first(limit + 2 * width), rate, alt).empty());
            for (unsigned count = 1; count <= max_frames; ++count) {
                auto data = buffer.first(count * 2 * width);
                for (unsigned i = 0; i < count * 2; ++i)
                    uac::encode(data.subspan(i * width, width), samples[i % samples.size()] >> shift);
                const auto packet = decoder.unpack(data, rate, alt);
                assert(packet.size() == count * sizeof(StereoFrame));
                PcmRing ring;
                assert(ring.write(packet));
                std::array<StereoFrame, 49> frames;
                assert(ring.read(frames) == count);
                for (unsigned i = 0; i < count; ++i) {
                    const auto mask = 0xffffffffu << shift;
                    assert(std::uint32_t(frames[i].left) == (samples[2 * i % samples.size()] & mask));
                    assert(std::uint32_t(frames[i].right) == (samples[(2 * i + 1) % samples.size()] & mask));
                }
                StereoPeak meter;
                meter.add(packet);
                assert(meter.sample(true) == 0x80000000u);
            }
        }
    }
}

void hid_capability_test()
{
    using namespace hid;
    Capabilities device{
        .identity = {0x1209, 0x51ea, 500},
        .rate_mask = 0xa5,
        .amp_enabled = true,
        .qualified = false,
        .supports_writes = true,
    };
    auto query = [&](Byte page, Capabilities::Availability state = {}) {
        Report request{feature, revision, caps, 0, 1};
        request[13] = page;
        assert(request.validate() == ok);
        auto reply = request.reply();
        device.encode(reply, state);
        assert(reply.opcode() == caps && reply.page() == page && reply[14] == 3);
        return reply;
    };

    auto info = query(0, {.high_speed = true, .pcm_ready = true, .can_save = true});
    const auto* p = info.payload();
    assert(p[0] == 0x1f && p[1] == 0x1f && p[2] == 1 && p[3] == MIZUNAGI_USB_CDC);
    assert(p[4] == 0xa5 && p[5] == 64 && p[6] == 1 && p[7] == 1);
    assert(read(p + 8, 2) == 0x1209 && read(p + 10, 2) == 0x51ea);
    assert(query(0, {true, false, true}).payload()[1] == 0x13);
    assert(query(0, {false, true, true}).payload()[1] == 0x13);
    assert(query(0, {true, true, false}).payload()[1] == 0x0f);

    auto limits = query(1);
    p = limits.payload();
    assert(limits.payload_length() == 48);
    for (unsigned i = 0; i < rates.size(); ++i)
        assert(read(p + i * 4) == rates[i].hz);
    assert(p[32] == 5 && p[33] == 10 && p[34] == 0x3f && p[35] == 10);
    assert(read(p + 36, 2) == 20 && read(p + 38, 2) == 20000);
    assert(read(p + 40, 2) == 1000 && read(p + 42, 2) == 1200);
    assert(std::int16_t(read(p + 44, 2)) == -3000 && read(p + 46, 2) == 600);

    auto meters = query(2);
    p = meters.payload();
    assert(meters.payload_length() == 24 && read(p, 2) == 500 && read(p + 2, 2) == 1500);
    assert(p[4] == 3 && p[5] == 60 && p[6] == 96 && p[7] == 2);
    assert(read(p + 8, 2) == 20 && read(p + 10, 2) == 20000 && read(p + 12, 2) == 300);
    assert(std::int16_t(read(p + 14, 2)) == -12000 && p[16] == 50 && p[17] == 100 && p[18] == 100);
    assert(p[19] == 2 && p[20] == 3 && p[21] == 1 && p[22] == 0);
    assert(p[23] == 120);

    device.qualified = true;
    device.supports_writes = false;
    info = query(0, {true, true, true});
    assert(info.payload()[0] == 0x0f && info.payload()[1] == 0x0f && query(2).payload()[22] == 0x0f);
}

void hid_command_test()
{
    using hid::Request;
    assert(hid::request(0x21, 0x09, 0x0301, 2) == Request::set_command);
    assert(hid::request(0x21, 0x09, 0x0301, 1) == Request::invalid);
    assert(hid::request(0x21, 0x09, 0x0301, 3) == Request::invalid);
    assert(hid::request(0x21, 0x09, 0x0302, 2) == Request::invalid);
    assert(hid::request(0x21, 0x09, 0x0201, 2) == Request::invalid);
    assert(hid::request(0xa1, 0x09, 0x0301, 2) == Request::invalid);
    assert(hid::request(0xa1, 0x01, 0x0301, 2) == Request::get_command);
    assert(hid::request(0xa1, 0x01, 0x0102, 64) == Request::get_input);
    assert(hid::request(0x21, 0x0a, 0x0000, 0) == Request::set_idle);
    assert(hid::request(0x21, 0x0a, 0x0100, 0) == Request::invalid);
    assert(hid::request(0xa1, 0x02, 0x0002, 1) == Request::get_idle);

    constexpr std::array<std::uint8_t, 2> reboot{1, 1};
    constexpr std::array<std::uint8_t, 2> downloader{1, 2};
    assert(hid::request(0x21, 9, 0x310, 64) == Request::set_feature);
    assert(hid::request(0x21, 9, 0x310, 65) == Request::invalid);
    assert(hid::request(0xa1, 1, 0x310, 63) == Request::invalid);
    assert(hid::request(0xa1, 1, 0x103, 64) == Request::get_input);
    hid::Mailbox box;
    hid::Work work{};
    hid::Report r{16, 1, 1, 0, 123};
    assert(!box.submit(std::span{r}.first(63), 0));
    assert(box.submit(r, 0) && box.response()[3] == hid::pending);
    assert(box.take(work) && !box.take(work));
    assert(box.submit(r, 1) && !box.take(work));
    r[13] = 1;
    assert(box.submit(r, 1) && box.response()[3] == hid::conflict);
    hid::Report poll{16, 1, 3, 0, 124};
    poll.put(0, work.ticket);
    assert(box.submit(poll, 2) && box.response()[3] == hid::pending);
    box.complete(work.ticket, work.request.reply(), 3);
    assert(box.submit(poll, 3) && box.response()[3] == hid::ok && box.response().id() == 124);
    assert(box.submit(poll, 5003) && box.response()[3] == hid::expired);
    r[13] = 3;
    assert(box.submit(r, 5004) && box.response()[3] == hid::invalid);
    r[13] = 0;
    r[2] = 99;
    assert(box.submit(r, 5005) && box.response()[3] == hid::unsupported);
    r[12] = 49;
    assert(box.submit(r, 5006) && box.response()[3] == hid::invalid);
    box.reset();
    assert(!box.take(work));
    // A completed, unread dump survives other requests rotating the retry cache.
    r = {16, 1, hid::diagnostic, 0, 1};
    r[13] = 6;
    assert(box.submit(r, 0) && box.take(work));
    poll.put(0, work.ticket);
    assert(box.submit(poll, 1) && box.response()[3] == hid::pending);
    box.complete(work.ticket, work.request.reply(), 2);
    for (unsigned i = 0; i < 24; ++i) {
        r = {16, 1, hid::caps, 0, hid::Byte(10 + i)};
        assert(box.submit(r, 3 + i) && box.take(work));
        box.complete(work.ticket, r.reply(), 3 + i);
    }
    assert(box.submit(poll, 40) && box.response()[3] == hid::ok && box.response()[13] == 6);
    hid::Commands commands;
    assert(!commands.accept(std::array<std::uint8_t, 2>{1, 3}));
    assert(!commands.accept(std::array<std::uint8_t, 2>{2, 1}));
    assert(!commands.accept(std::span{reboot}.first(1)));
    assert(!commands.accept(std::array<std::uint8_t, 3>{1, 1, 0}));
    assert(commands.pending_reset() == ResetTarget::none);
    assert(commands.accept(reboot));
    assert(!commands.accept(downloader));
    assert(commands.pending_reset() == ResetTarget::application);

    hid::Commands bootloader_command;
    assert(bootloader_command.accept(downloader));
    assert(!bootloader_command.request_reset(ResetTarget::application));
    assert(bootloader_command.pending_reset() == ResetTarget::rom_downloader);

    hid::Commands serial_reboot;
    assert(serial_reboot.request_reset(ResetTarget::application));
    assert(!serial_reboot.accept(downloader));
    assert(serial_reboot.pending_reset() == ResetTarget::application);
}

#if MIZUNAGI_USB_CDC
void cdc_request_test()
{
    using cdc::Request;
    for (const bool high_speed : {false, true}) {
        const auto ctrl = cdc::control_interface(high_speed);
        assert(cdc::request(high_speed, 0x21, 0x20, 0, ctrl, 7) == Request::set_line_coding);
        assert(cdc::request(high_speed, 0xa1, 0x21, 0, ctrl, 7) == Request::get_line_coding);
        assert(cdc::request(high_speed, 0x21, 0x22, 3, ctrl, 0) == Request::set_control_line_state);
        assert(cdc::request(high_speed, 0x21, 0x22, 4, ctrl, 0) == Request::invalid);
        assert(cdc::request(high_speed, 0x21, 0x22, 1, ctrl, 7) == Request::invalid);
        assert(cdc::request(high_speed, 0x21, 0x20, 0, cdc::data_interface(high_speed), 7) == Request::invalid);
        assert(cdc::request(high_speed, 0xa1, 0x21, 0, 0, 7) == Request::invalid);
        assert(cdc::request(high_speed, 0x21, 0x20, 0, ctrl, 6) == Request::invalid);
        assert(cdc::request(high_speed, 0xa1, 0x20, 0, ctrl, 7) == Request::invalid);
    }
    cdc::Control control;
    assert(uac::decode(std::span{control.line_coding}.first(4)) == 115200 && !control.dtr);
    const std::array<std::uint8_t, 7> requested{0x80, 0x25, 0, 0, 0, 2, 7};
    assert(control.set_line_coding(requested) && control.line_coding == requested && !control.dtr);
    assert(!control.set_line_coding(std::span{requested}.first(6)) && control.line_coding == requested);
}
#endif

void console_line_test()
{
    ConsoleLine line;
    const auto enter = [&line](std::string_view text, char end = '\n') {
        for (const char byte : text) {
            assert(line.add(byte) == Command::none);
        }
        return line.add(end);
    };
    assert(enter("  status\t", '\r') == Command::status);
    assert(line.add('\n') == Command::none);
    assert(enter("help") == Command::help);
    assert(enter("dac info") == Command::dac_info);
    assert(enter("dac dump") == Command::dac_dump);
    assert(enter("dac lock") == Command::dac_lock);
    assert(enter("power status") == Command::power_status);
    assert(enter("usb status") == Command::usb_status);
    assert(enter("audio stats") == Command::audio_stats);
    assert(enter("audio timing") == Command::audio_timing);
    assert(enter("temp") == Command::temperature);
    assert(enter("log level debug") == Command::log_debug);
    assert(enter("log level info") == Command::log_info);
    assert(enter("reboot") == Command::reboot);
    assert(enter("reboot now") == Command::invalid);
    assert(enter({"reboot\0tail", 11}) == Command::invalid);
    for (unsigned i = 0; i < 65; ++i) {
        assert(line.add(' ') == Command::none);
    }
    assert(enter("reboot") == Command::invalid);
    assert(enter(" status ") == Command::status);
}

void console_queue_test()
{
    ByteQueue<8> queue;
    assert(queue.write(std::span{"abcdefg", 7}));
    assert(!queue.write(std::span{"12", 2}));
    std::array<char, 8> bytes{};
    assert(queue.peek(bytes) == 7 && std::string_view(bytes.data(), 7) == "abcdefg");
    queue.consume(5);
    assert(queue.write(std::span{"hijklm", 6}));
    assert(queue.peek(bytes) == 8 && std::string_view(bytes.data(), 8) == "fghijklm");
    queue.reset();
    assert(queue.empty());
}

void uart_receive_test()
{
    UartRx rx;
    ConsoleLine line;
    const auto send = [&rx](std::string_view text) {
        for (char byte : text) {
            rx.receive(byte);
        }
    };
    const auto next = [&] {
        char byte;
        while (rx.read(byte)) {
            if (const auto command = line.add(byte); command != Command::none) {
                return command;
            }
        }
        return Command::none;
    };

    send("status\r\nreboo");
    assert(next() == Command::status);
    assert(next() == Command::none);
    rx.lose_data();
    send("t\r\nstatus\n");
    assert(next() == Command::invalid);
    assert(next() == Command::status);

    for (unsigned i = 0; i < 256; ++i) {
        rx.receive('\n');
    }
    send("bad\n"); // A full queue cannot accept the recovery marker yet.
    assert(next() == Command::none);
    send("reboot\rstatus\n");
    assert(next() == Command::invalid);
    assert(next() == Command::status);
    assert(next() == Command::none);
}

void vbus_dip_test()
{
    assert(vbus_event(true, true, false) == VbusEvent::unchanged);
    assert(vbus_event(true, true, true) == VbusEvent::interrupted);
    assert(vbus_event(true, false, false) == VbusEvent::interrupted);
    assert(vbus_event(true, false, true) == VbusEvent::interrupted);
    assert(vbus_event(false, true, false) == VbusEvent::restored);
    assert(vbus_event(false, false, false) == VbusEvent::unchanged);

    VbusFilter filter;
    constexpr auto keep = VbusEvent::unchanged;
    constexpr auto stop = VbusEvent::interrupted;
    assert(filter.sample(0, true, true, false, false) == keep);
    assert(filter.sample(4, true, true, true, false) == VbusEvent::ignored_dip);
    assert(filter.sample(5, true, true, true, false) == keep);
    assert(filter.sample(10, true, true, false, false) == keep);
    assert(filter.sample(15, true, true, false, false) == stop);
    assert(filter.sample(16, true, false, true, false) == VbusEvent::restored);
    assert(filter.sample(20, true, true, false, false) == keep);
    assert(filter.sample(25, true, true, true, false) == stop);
    assert(filter.sample(30, true, true, false, false) == keep);
    assert(filter.sample(31, true, true, true, true) == stop);
    assert(filter.sample(40, false, true, false, false) == stop);
    assert(filter.sample(95, true, true, false, false) == keep);
    assert(filter.sample(100, false, true, true, false) == stop);
    assert(filter.sample(UINT32_MAX, true, true, false, false) == keep);
    assert(filter.sample(3, true, true, true, false) == VbusEvent::ignored_dip);
}

} // namespace

void test_usb()
{
    descriptor_test();
    pcm_packet_test();
    hid_capability_test();
    hid_command_test();
#if MIZUNAGI_USB_CDC
    cdc_request_test();
#endif
    console_line_test();
    console_queue_test();
    uart_receive_test();
    vbus_dip_test();
}

} // namespace mizunagi::tests
