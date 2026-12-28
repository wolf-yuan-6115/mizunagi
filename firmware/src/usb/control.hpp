#pragma once

#include "audio/journal.hpp"
#include "streams.hpp"

#include <optional>

namespace mizunagi {
class Board;
class Console;
class UsbAudio;
} // namespace mizunagi

namespace mizunagi::hid {

// Foreground owner of HID requests, deferred saves and live reports.
// USB interrupt handlers communicate through the mailbox and IN callbacks.
class Control {
public:
    Control(UsbAudio& usb, Board& board, Console& console)
        : usb_(usb), board_(board), console_(console) {}

    void initialize();
    void service();

private:
    Status dispatch(const Work& work, Report& reply, Word now);
    Status begin_save(const Work& work, Report& reply, Word now);
    void service_save(Word now, bool cancel);
    void maintain_storage();
    void service_measurements(Word now);
    void poll_input();

    UsbAudio& usb_;
    Board& board_;
    Console& console_;

    Word usb_generation_{};
    Word playback_session_{};
    Word pcm_rate_{};
    Streams streams_;
    Word deliveries_{};

    struct PendingSave {
        Work work;
        Word started;
        Byte startup_slot; // Zero saves the active profile.
    };
    std::optional<PendingSave> save_;
    eq::Journal journal_;
    eq::Journal::Write writer_{};
    bool maintenance_fault_{};
};

} // namespace mizunagi::hid
