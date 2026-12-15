#pragma once

#include "console_line.hpp"
#include "log.hpp"
#include "usb_audio.hpp"

namespace mizunagi {

class Console {
public:
    Console(Board& board, UsbAudio& usb, Playback& playback)
        : board_(board), usb_(usb), playback_(playback), port_(UsbAudio::cdc()) {}
    void service(std::uint32_t now);

private:
    void respond(const char* format, ...) __attribute__((format(printf, 2, 3)));
    void execute(Command command, std::uint32_t now);
    void start_dac(Command command, std::uint32_t now);
    void service_dac(std::uint32_t now);
    void start_temperature(std::uint32_t now);
    void service_temperature(std::uint32_t now);
    void service_reboot(std::uint32_t now);

    Board& board_;
    UsbAudio& usb_;
    Playback& playback_;
    CdcAcm& port_;
    ConsoleLine input_;
    logging::Line pending_reply_{};
    std::uint32_t session_{};
    Command operation_{};
    unsigned dac_index_{};
    std::uint32_t next_dac_read_{};
    std::uint32_t dac_session_{};
    std::uint32_t dac_stop_sequence_{};
    std::uint32_t dac_lock_sequence_{};
    std::uint32_t dpll_ratio_{};
    std::uint32_t temperature_calibration_{};
    std::uint32_t temperature_started_{};
    std::optional<std::uint32_t> reboot_session_;
    std::uint32_t reboot_requested_at_{};
};

} // namespace mizunagi
