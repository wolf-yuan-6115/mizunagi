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

#include "console.hpp"

#include "uart.hpp"
#include "fsl_clock.h"
#include "fsl_tempmon.h"

#include <cinttypes>

namespace mizunagi {
namespace {

constexpr std::uint8_t chip_status = 0x40;
constexpr std::uint8_t dpll_lsb = 0x42;
constexpr unsigned dpll_bytes = 4;
constexpr std::uint32_t dac_mclk = 80000000;
constexpr std::uint32_t reply_timeout_ms = 100;
constexpr std::uint32_t usb_detach_ms = 100;
constexpr auto dump_registers = std::to_array<std::uint8_t>({
    0x00, 0x01, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E,
    0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F,
    0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D,
});

constexpr const char* on_off(bool on) { return on ? "on" : "off"; }

constexpr std::uint32_t dpll_rate(std::uint32_t ratio)
{
    return (std::uint64_t{ratio} * dac_mclk + (std::uint64_t{1} << 31)) >> 32;
}

static_assert(dpll_rate(2576980) == 48000);
static_assert(dpll_rate(20615843) == 384000);

void stop_temperature()
{
    TEMPMON->TEMPSENSE0_CLR = TEMPMON_TEMPSENSE0_MEASURE_TEMP_MASK;
    TEMPMON->TEMPSENSE0_SET = TEMPMON_TEMPSENSE0_POWER_DOWN_MASK;
}

} // namespace

void Console::respond(Terminal& terminal, const char* format, ...)
{
    std::va_list args;
    va_start(args, format);
    terminal.pending_reply = logging::format_reply(format, args);
    va_end(args);
}

void Console::service_input(Terminal& terminal, std::uint32_t now, auto read)
{
    if (terminal.pending_reply.size || operation_port_ == &terminal) {
        return;
    }
    if (terminal.help_index < console_commands.size()) {
        const auto& entry = console_commands[terminal.help_index++];
        respond(terminal, "%-15s  %s", entry.name, entry.summary);
        return;
    }
    char byte;
    for (unsigned budget = 0; budget < 64 && read(byte); ++budget) {
        if (const auto command = terminal.input.add(byte); command != Command::none) {
            execute(terminal, command, now);
            break;
        }
    }
}

void Console::service(std::uint32_t now)
{
    if (reset_target_ == ResetTarget::none) {
        if (const auto target = usb_.pending_reset(); target != ResetTarget::none) {
            begin_reset(target, now);
            logging::write(logging::Level::info, "hid", "%s requested",
                           target == ResetTarget::rom_downloader ? "ROM downloader" : "Reboot");
        }
    }
#if MIZUNAGI_USB_CDC
    auto& cdc = UsbAudio::cdc();
    const auto session = cdc.session();
    if (session.generation != cdc_session_) {
        if (operation_port_ == &cdc_) {
            cancel_operation();
        }
        cdc_ = {};
        cdc_session_ = session.generation;
    }
    if (session.open && cdc_.pending_reply.size && cdc.reply(cdc_session_, cdc_.pending_reply.text())) {
        cdc_.pending_reply.size = 0;
    }
#endif
    if (uart_.pending_reply.size && uart::write(uart_.pending_reply.text())) {
        uart_.pending_reply.size = 0;
    }
    if (reset_target_ != ResetTarget::none) {
        service_reset(now);
        return;
    }
    if (operation_ != Command::none && (!operation_port_ || !operation_port_->pending_reply.size)) {
        if (operation_ == Command::temperature) {
            service_temperature(now);
        } else {
            service_dac(now);
        }
    }
    service_input(uart_, now, uart::read);
#if MIZUNAGI_USB_CDC
    if (!reboot_port_ && session.open) {
        service_input(cdc_, now, [&cdc, session](char& byte) { return cdc.read(session.generation, byte); });
    }
#endif
}

void Console::execute(Terminal& terminal, Command command, std::uint32_t now)
{
    switch (command) {
    case Command::help:
        terminal.help_index = 0;
        break;
    case Command::status: {
        const auto usb = usb_.state();
        const auto power = Board::audio_power_state();
        const auto dac = playback_.dac_access();
        respond(terminal, "Uptime=%" PRIu64 " ms VBUS=%s jack=%s USB=%s playback=%s DAC=%s amp request=%s",
                Board::uptime_milliseconds(), on_off(usb.vbus), board_.jack_confirmed() ? "confirmed" : "unconfirmed",
                usb.suspended ? "suspended" : (usb.configured ? "configured" : "unconfigured"),
                playback_.phase_name(), dac == DacAccess::ready ? "ready" : (dac == DacAccess::off ? "off" : "busy"),
                on_off(power.amp_requested));
        break;
    }
    case Command::dac_info:
    case Command::dac_dump:
    case Command::dac_lock:
        switch (start_dac(&terminal, command, now)) {
        case hid::busy: respond(terminal, "Diagnostics or DAC busy"); break;
        case hid::unavailable: respond(terminal, "DAC off"); break;
        case hid::interrupted: respond(terminal, "DAC playback stopped"); break;
        default: break;
        }
        break;
    case Command::power_status: {
        const auto power = Board::audio_power_state();
        respond(terminal, "%s | AVCC=%s DVDD=%s analog=%s MCLK=%s reset=%s amp request=%s",
                playback_.phase_name(), on_off(power.avcc), on_off(power.dvdd), on_off(power.analog),
                on_off(power.mclk), power.reset_released ? "released" : "asserted", on_off(power.amp_requested));
        break;
    }
    case Command::usb_status: {
        const auto usb = usb_.state();
        // Keep all six 10-digit counters within the 160-byte reply, including prompt and CRLF.
        respond(terminal, "USB %s cfg=%u alt=%u susp=%u VBUS=%s %" PRIu32 "Hz"
                " edges=%" PRIu32 " ignored=%" PRIu32 " stops=%" PRIu32 " resets=%" PRIu32
                " resumes=%" PRIu32 " LEDerr=%" PRIu32,
                usb.high_speed ? "480M" : "12M", unsigned(usb.configured),
                unsigned(usb.alternate), unsigned(usb.suspended), on_off(usb.vbus), usb.rate,
                counters.vbus_edges, counters.ignored_dips, counters.vbus_interruptions,
                counters.usb_resets, counters.usb_resumes, counters.led_errors);
        break;
    }
    case Command::audio_stats:
        respond(terminal, "PCM=%u/%u frames underruns=%" PRIu32 " overruns=%" PRIu32 " malformed=%" PRIu32
                " USB errors=%" PRIu32 " stream faults=%" PRIu32,
                board_.queued_frames(), PcmRing::capacity, counters.underrun_blocks, counters.overruns,
                counters.malformed_packets, counters.usb_transfer_errors, counters.stream_faults);
        break;
    case Command::audio_timing: {
        const auto timing = board_.audio_timing();
        respond(terminal, logging::audio_timing_format, timing.packets, timing.intervals, timing.received,
                timing.requested, timing.missing, timing.max_rearm_cycles, timing.max_refill_cycles);
        break;
    }
    case Command::temperature:
        switch (start_temperature(&terminal, now)) {
        case hid::busy: respond(terminal, "Diagnostics busy"); break;
        case hid::unavailable: respond(terminal, "Temperature calibration unavailable"); break;
        default: break;
        }
        break;
    case Command::log_debug:
        logging::set_level(logging::Level::debug);
        respond(terminal, "Log level debug");
        break;
    case Command::log_info:
        logging::set_level(logging::Level::info);
        respond(terminal, "Log level info");
        break;
    case Command::reboot:
        if (!usb_.request_serial_reboot()) {
            respond(terminal, "Reset already requested");
            break;
        }
        respond(terminal, "Rebooting");
        reboot_port_ = &terminal;
#if MIZUNAGI_USB_CDC
        reboot_cdc_session_ = cdc_session_;
#endif
        begin_reset(ResetTarget::application, now);
        logging::write(logging::Level::info, &terminal == &uart_ ? "uart" : "usb", "Reboot requested");
        break;
    case Command::invalid:
        respond(terminal, "Invalid command, try help");
        break;
    case Command::none:
        break;
    }
}

void Console::disconnect_hid()
{
    if (hid_ticket_)
        cancel_operation();
    dump_valid_ = false;
}

hid::Status Console::diagnostic(const hid::Work& work, hid::Report& out, std::uint32_t now)
{
    const auto page = work.request.page();
    out[14] = 8;
    PlaybackRequest run;
    UsbState usb;
    {
        // A host format change can start a new session even at the same rate.
        InterruptGuard guard;
        run = usb_.request();
        usb = usb_.state();
    }
    out.put(0, run.session);
    switch (page) {
    case 0: {
        const auto power = Board::audio_power_state();
        const auto uptime = Board::uptime_milliseconds();
        out.put(4, uptime);
        out.put(8, uptime >> 32);
        out.put(12, usb.rate);
        out.put(16,
                usb.high_speed | usb.configured << 1 | usb.suspended << 2 | usb.vbus << 3 | (usb.alternate != 0) << 4 |
                    run.plug_confirmed << 5,
                1);
        out.put(17,
                power.avcc | power.dvdd << 1 | power.analog << 2 | power.mclk << 3 | power.reset_released << 4 |
                    power.amp_requested << 5,
                1);
        out.put(18, static_cast<unsigned>(playback_.dac_access()), 1);
        out.put(19, playback_.phase(), 1);
        out.put(20, playback_.fault_count());
        out.put(24, run.stop_sequence);
        out.put(28, usb_.muted(), 1);
        out.put(29, usb_.attenuation(), 1);
        out.put(30, run.bit_depth, 1);
        return hid::ok;
    }
    case 1: {
        unsigned offset = 0;
        for (const std::uint32_t value :
             {counters.usb_packets, counters.malformed_packets, counters.overruns, counters.underrun_blocks,
              counters.stream_faults, counters.usb_transfer_errors, counters.vbus_edges, counters.ignored_dips,
              counters.vbus_interruptions, counters.usb_resets, counters.usb_resumes, counters.led_errors}) {
            out.put(offset, value);
            offset += 4;
        }
        return hid::ok;
    }
    case 2: {
        const auto t = board_.audio_timing();
        out.put(4, board_.queued_frames(), 2);
        out.put(6, PcmRing::capacity, 2);
        out.put(8, t.packets);
        out.put(12, t.intervals);
        out.put(16, t.received);
        out.put(20, t.requested);
        out.put(24, t.missing);
        out.put(28, t.max_rearm_cycles);
        out.put(32, t.max_refill_cycles);
        out.put(36, Board::stack_margin(), 2);
        return hid::ok;
    }
    case 7:
        if (!dump_valid_ || run.session != dac_session_ || run.stop_sequence != dac_stop_sequence_ ||
            playback_.dac_access() != DacAccess::ready)
            return hid::unavailable;
        out.put(4, dump_generation_);
        for (unsigned i = 40; i < dump_.size(); ++i)
            out.put(i - 32, dump_[i], 1);
        return hid::ok;
    default:
        break;
    }
    const auto status = page == 3 ? start_temperature(nullptr, now)
                                  : start_dac(nullptr,
                                              page == 4   ? Command::dac_info
                                              : page == 5 ? Command::dac_lock
                                                          : Command::dac_dump,
                                              now);
    if (status == hid::pending) {
        hid_ticket_ = work.ticket;
        hid_reply_ = out;
    }
    return status;
}

void Console::finish(hid::Status status, const char* format, auto... values)
{
    if (operation_port_) {
        respond(*operation_port_, format, values...);
    } else {
        hid_reply_[3] = status;
        InterruptGuard guard;
        UsbAudio::mailbox.complete(hid_ticket_, hid_reply_, Board::milliseconds());
    }
    cancel_operation();
}

hid::Status Console::start_dac(Terminal* terminal, Command command, std::uint32_t now)
{
    if (operation_ != Command::none)
        return hid::busy;
    if (playback_.dac_access() == DacAccess::off)
        return hid::unavailable;
    if (playback_.dac_access() != DacAccess::ready)
        return hid::busy;
    const auto stream = usb_.request();
    if (!stream.rate)
        return hid::interrupted;
    dump_valid_ = false;
    operation_port_ = terminal;
    operation_ = command;
    dac_index_ = 0;
    next_dac_read_ = now;
    dac_session_ = stream.session;
    dac_stop_sequence_ = stream.stop_sequence;
    dac_lock_sequence_ = board_.lock_sequence();
    dpll_ratio_ = 0;
    return hid::pending;
}

void Console::service_dac(std::uint32_t now)
{
    if (static_cast<std::int32_t>(now - next_dac_read_) < 0) {
        return;
    }
    const auto stream = usb_.request();
    if (playback_.dac_access() != DacAccess::ready || stream.session != dac_session_ ||
        stream.stop_sequence != dac_stop_sequence_) {
        finish(hid::interrupted, "DAC read interrupted by playback transition");
        return;
    }
    next_dac_read_ = now + 1;
    std::uint8_t address = chip_status;
    if (operation_ == Command::dac_dump) {
        address = dump_registers[dac_index_];
    } else if (operation_ == Command::dac_lock && dac_index_ > 0 && dac_index_ <= dpll_bytes) {
        address = dpll_lsb + dac_index_ - 1;
    }

    std::uint8_t value;
    if (!board_.read_diagnostic_dac(address, value)) {
        finish(hid::failed, "DAC I2C read failed at 0x%02X", unsigned(address));
        return;
    }

    const auto after = usb_.request();
    if (after.session != dac_session_ || after.stop_sequence != dac_stop_sequence_) {
        finish(hid::interrupted, "DAC read interrupted by playback transition");
        return;
    }
    if (operation_ == Command::dac_info) {
        const auto id = (value >> 2) & 7u;
        hid_reply_.put(4, value, 1);
        hid_reply_.put(5, id, 1);
        hid_reply_.put(6, (value & 0x20) ? 'V' : 'W', 1);
        finish(hid::ok, "DAC %s ID=0x%X revision=%c status=0x%02X", id == 4 ? "ES9018K2M" : "unknown", id,
               (value & 0x20) ? 'V' : 'W', unsigned(value));
    } else if (operation_ == Command::dac_dump) {
        if (operation_port_) {
            respond(*operation_port_, "0x%02X 0x%02X", unsigned(address), unsigned(value));
        } else {
            dump_[dac_index_] = value;
        }
        if (++dac_index_ == dump_registers.size()) {
            if (operation_port_) {
                cancel_operation();
            } else {
                dump_valid_ = true;
                hid_reply_.put(4, ++dump_generation_);
                for (unsigned i=0; i<40; ++i) hid_reply_.put(8+i, dump_[i], 1);
                finish(hid::ok, "");
            }
        }
    } else if (address != chip_status) {
        // Reading the ratio LSB first latches the remaining bytes in the DAC.
        dpll_ratio_ |= std::uint32_t{value} << (8 * (dac_index_ - 1));
        ++dac_index_;
    } else if ((value & 1) == 0 || !board_.locked()) {
        hid_reply_.put(4, 0, 1);
        finish(hid::ok, "DPLL unlocked, measured rate unavailable");
    } else if (board_.lock_sequence() != dac_lock_sequence_) {
        finish(hid::interrupted, "DPLL lock changed, measured rate unavailable");
    } else if (dac_index_ == dpll_bytes + 1) {
        hid_reply_.put(4, 1, 1);
        hid_reply_.put(5, dpll_rate(dpll_ratio_));
        finish(hid::ok, "DPLL locked, measured rate=%" PRIu32 " Hz (nominal 80 MHz MCLK)", dpll_rate(dpll_ratio_));
    } else {
        ++dac_index_;
    }
}

hid::Status Console::start_temperature(Terminal* terminal, std::uint32_t now)
{
    if (operation_ != Command::none) return hid::busy;
    const bool gate_enabled = (CCM->CCGR2 & CCM_CCGR2_CG6_MASK) != 0;
    if (!gate_enabled) {
        CLOCK_EnableClock(kCLOCK_Ocotp);
    }
    temperature_calibration_ = OCOTP->ANA1;
    if (!gate_enabled) {
        CLOCK_DisableClock(kCLOCK_Ocotp);
    }
    const auto hot = (temperature_calibration_ & TEMPMON_HOTCOUNTMASK) >> TEMPMON_HOTCOUNTSHIFT;
    const auto room = (temperature_calibration_ & TEMPMON_ROOMCOUNTMASK) >> TEMPMON_ROOMCOUNTSHIFT;
    if (hot == 0 || room <= hot || (temperature_calibration_ & TEMPMON_HOTTEMPMASK) <= 25) {
        return hid::unavailable;
    }
    TEMPMON->TEMPSENSE1_CLR = TEMPMON_TEMPSENSE1_MEASURE_FREQ_MASK; // One conversion.
    TEMPMON->TEMPSENSE0_CLR = TEMPMON_TEMPSENSE0_POWER_DOWN_MASK;
    TEMPMON->TEMPSENSE0_SET = TEMPMON_TEMPSENSE0_MEASURE_TEMP_MASK;
    temperature_started_ = now;
    operation_port_ = terminal;
    operation_ = Command::temperature;
    return hid::pending;
}

void Console::service_temperature(std::uint32_t now)
{
    const auto elapsed = now - temperature_started_;
    if (!elapsed) {
        return;
    }
    const auto sense = TEMPMON->TEMPSENSE0;
    if (sense & TEMPMON_TEMPSENSE0_FINISHED_MASK) {
        const auto count = int((sense & TEMPMON_TEMPSENSE0_TEMP_CNT_MASK) >> TEMPMON_TEMPSENSE0_TEMP_CNT_SHIFT);
        const auto hot = int((temperature_calibration_ & TEMPMON_HOTCOUNTMASK) >> TEMPMON_HOTCOUNTSHIFT);
        const auto room = int((temperature_calibration_ & TEMPMON_ROOMCOUNTMASK) >> TEMPMON_ROOMCOUNTSHIFT);
        const auto hot_c = int((temperature_calibration_ & TEMPMON_HOTTEMPMASK) >> TEMPMON_HOTTEMPSHIFT);
        const auto tenths = hot_c * 10 - (count - hot) * (hot_c - 25) * 10 / (room - hot);
        const auto magnitude = tenths < 0 ? -tenths : tenths;
        hid_reply_.put(4, tenths, 2);
        finish(hid::ok, "MCU die temperature %s%d.%d C", tenths < 0 ? "-" : "", magnitude / 10, magnitude % 10);
    } else if (elapsed >= 25) {
        finish(hid::timeout, "Temperature conversion timed out");
    }
}

void Console::cancel_operation()
{
    if (operation_ == Command::temperature) {
        stop_temperature();
    }
    operation_port_ = nullptr;
    operation_ = Command::none;
    hid_ticket_ = 0;
}

void Console::begin_reset(ResetTarget target, std::uint32_t now)
{
    cancel_operation();
    reset_target_ = target;
    reset_requested_at_ = now;
    playback_.request_shutdown();
}

void Console::service_reset(std::uint32_t now)
{
    if (!playback_.shutdown_complete()) {
        return;
    }
    if (!reboot_port_) {
        // Let EP0 finish the HID report's status stage, then give the host time to see USB detach.
        if (!usb_detached_at_ && now - reset_requested_at_ >= reply_timeout_ms) {
            usb_.detach_for_reset();
            usb_detached_at_ = now;
        }
        if (usb_detached_at_ && now - *usb_detached_at_ >= usb_detach_ms) {
            reset(reset_target_);
        }
        return;
    }
    bool reply_sent = !reboot_port_->pending_reply.size && uart::idle();
#if MIZUNAGI_USB_CDC
    if (reboot_port_ == &cdc_) {
        reply_sent = reply_sent && UsbAudio::cdc().replies_idle(reboot_cdc_session_);
    }
#endif
    if (reply_sent || now - reset_requested_at_ >= reply_timeout_ms) {
        reset(reset_target_);
    }
}

} // namespace mizunagi
