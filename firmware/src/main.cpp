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
    LedDisplay display(settings::loudest);
    DebouncedButton up, down, mode;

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
        const bool change_mode = mode.pressed(Board::button_pressed(16), now);
        if ((increase != decrease) && volume.step(increase)) {
            usb.local_volume_changed();
        }
        playback.service(now, usb.request());
        const auto state = usb.display_state(now);
        leds.service(display.update(now, state.awake, change_mode, state.attenuation, state.muted, state.peak),
                     !state.awake);
        __WFI();
    }
}
