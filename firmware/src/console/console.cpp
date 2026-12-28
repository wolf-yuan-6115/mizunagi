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
    if (operation_port_ && !operation_port_->pending_reply.size) {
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
        start_dac(terminal, command, now);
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
                unsigned(usb.streaming), unsigned(usb.suspended), on_off(usb.vbus), usb.rate,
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
        start_temperature(terminal, now);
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
        respond(terminal, "Invalid command");
        break;
    case Command::none:
        break;
    }
}

void Console::start_dac(Terminal& terminal, Command command, std::uint32_t now)
{
    if (operation_port_) {
        respond(terminal, "Diagnostics busy");
        return;
    }
    switch (playback_.dac_access()) {
    case DacAccess::off:
        respond(terminal, "DAC off");
        return;
    case DacAccess::busy:
        respond(terminal, "DAC busy");
        return;
    case DacAccess::ready:
        break;
    }
    const auto stream = usb_.request();
    if (!stream.rate) {
        respond(terminal, "DAC playback stopped");
        return;
    }
    operation_port_ = &terminal;
    operation_ = command;
    dac_index_ = 0;
    next_dac_read_ = now;
    dac_session_ = stream.session;
    dac_stop_sequence_ = stream.stop_sequence;
    dac_lock_sequence_ = board_.lock_sequence();
    dpll_ratio_ = 0;
}

void Console::service_dac(std::uint32_t now)
{
    if (static_cast<std::int32_t>(now - next_dac_read_) < 0) {
        return;
    }
    auto& terminal = *operation_port_;
    const auto stream = usb_.request();
    if (playback_.dac_access() != DacAccess::ready || stream.session != dac_session_ ||
        stream.stop_sequence != dac_stop_sequence_) {
        respond(terminal, "DAC read interrupted by playback transition");
        operation_port_ = nullptr;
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
        respond(terminal, "DAC I2C read failed at 0x%02X", unsigned(address));
        operation_port_ = nullptr;
        return;
    }

    if (operation_ == Command::dac_info) {
        const auto id = (value >> 2) & 7u;
        respond(terminal, "DAC %s ID=0x%X revision=%c status=0x%02X", id == 4 ? "ES9018K2M" : "unknown",
                id, (value & 0x20) ? 'V' : 'W', unsigned(value));
        operation_port_ = nullptr;
    } else if (operation_ == Command::dac_dump) {
        respond(terminal, "0x%02X 0x%02X", unsigned(address), unsigned(value));
        if (++dac_index_ == dump_registers.size()) {
            operation_port_ = nullptr;
        }
    } else if (address != chip_status) {
        // Reading the ratio LSB first latches the remaining bytes in the DAC.
        dpll_ratio_ |= std::uint32_t{value} << (8 * (dac_index_ - 1));
        ++dac_index_;
    } else if ((value & 1) == 0 || !board_.locked()) {
        respond(terminal, "DPLL unlocked, measured rate unavailable");
        operation_port_ = nullptr;
    } else if (board_.lock_sequence() != dac_lock_sequence_) {
        respond(terminal, "DPLL lock changed, measured rate unavailable");
        operation_port_ = nullptr;
    } else if (dac_index_ == dpll_bytes + 1) {
        respond(terminal, "DPLL locked, measured rate=%" PRIu32 " Hz (nominal 80 MHz MCLK)", dpll_rate(dpll_ratio_));
        operation_port_ = nullptr;
    } else {
        ++dac_index_;
    }
}

void Console::start_temperature(Terminal& terminal, std::uint32_t now)
{
    if (operation_port_) {
        respond(terminal, "Diagnostics busy");
        return;
    }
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
        respond(terminal, "Temperature calibration unavailable");
        return;
    }
    TEMPMON->TEMPSENSE1_CLR = TEMPMON_TEMPSENSE1_MEASURE_FREQ_MASK; // One conversion.
    TEMPMON->TEMPSENSE0_CLR = TEMPMON_TEMPSENSE0_POWER_DOWN_MASK;
    TEMPMON->TEMPSENSE0_SET = TEMPMON_TEMPSENSE0_MEASURE_TEMP_MASK;
    temperature_started_ = now;
    operation_port_ = &terminal;
    operation_ = Command::temperature;
}

void Console::service_temperature(std::uint32_t now)
{
    const auto elapsed = now - temperature_started_;
    if (!elapsed) {
        return;
    }
    auto& terminal = *operation_port_;
    const auto sense = TEMPMON->TEMPSENSE0;
    if (sense & TEMPMON_TEMPSENSE0_FINISHED_MASK) {
        const auto count = int((sense & TEMPMON_TEMPSENSE0_TEMP_CNT_MASK) >> TEMPMON_TEMPSENSE0_TEMP_CNT_SHIFT);
        const auto hot = int((temperature_calibration_ & TEMPMON_HOTCOUNTMASK) >> TEMPMON_HOTCOUNTSHIFT);
        const auto room = int((temperature_calibration_ & TEMPMON_ROOMCOUNTMASK) >> TEMPMON_ROOMCOUNTSHIFT);
        const auto hot_c = int((temperature_calibration_ & TEMPMON_HOTTEMPMASK) >> TEMPMON_HOTTEMPSHIFT);
        const auto tenths = hot_c * 10 - (count - hot) * (hot_c - 25) * 10 / (room - hot);
        const auto magnitude = tenths < 0 ? -tenths : tenths;
        respond(terminal, "MCU die temperature %s%d.%d C", tenths < 0 ? "-" : "", magnitude / 10, magnitude % 10);
    } else if (elapsed >= 25) {
        respond(terminal, "Temperature conversion timed out");
    } else {
        return;
    }
    cancel_operation();
}

void Console::cancel_operation()
{
    if (operation_port_ && operation_ == Command::temperature) {
        stop_temperature();
    }
    operation_port_ = nullptr;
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
