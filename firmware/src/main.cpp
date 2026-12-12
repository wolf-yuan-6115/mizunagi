#include "board.hpp"
#include "controls.hpp"
#include "led.hpp"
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
    LedStrip leds;
    DebouncedButton up, down;

    board.initialize();
    leds.initialize();
    if (!usb.start()) {
        board.amp_off();
        for (;;) {
            __WFI();
        }
    }

    for (;;) {
        usb.sample_vbus();
        const auto now = Board::milliseconds();
        const bool increase = up.pressed(Board::button_pressed(18), now);
        const bool decrease = down.pressed(Board::button_pressed(17), now);
        if ((increase != decrease) && volume.step(increase)) {
            usb.local_volume_changed();
        }
        playback.service(now, usb.request(board.jack_confirmed()));
        leds.service(now, usb.awake() ? volume.bar() : 0);
        __WFI();
    }
}
