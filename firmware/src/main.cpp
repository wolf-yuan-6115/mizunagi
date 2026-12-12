#include "board.hpp"
#include "settings.hpp"
#include "usb_audio.hpp"

#include "fsl_device_registers.h"

void firmware_main()
{
    using namespace mizunagi;
    Board board(settings::amp_enabled, settings::jack_active_high);
    Volume volume(settings::loudest);
    UsbAudio usb(board, volume, settings::identity, settings::rate_mask);
    Playback playback(board, volume, settings::amp_enabled);
    board.initialize();
    if (!usb.start()) {
        board.amp_off();
        return;
    }

    std::uint32_t jack_changed_at = Board::milliseconds();
    bool inserted = false;
    for (;;) {
        const auto now = Board::milliseconds();
        const bool jack = board.jack_inserted();
        if (jack != inserted) {
            inserted = jack;
            jack_changed_at = now;
        }
        usb.sample_vbus();
        playback.service(now, usb.request(inserted && now - jack_changed_at >= 20));
        __WFI();
    }
}
