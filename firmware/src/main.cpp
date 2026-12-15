#include "board.hpp"
#include "controls.hpp"
#include "led.hpp"
#include "log.hpp"
#include "settings.hpp"
#include "usb_audio.hpp"

#if MIZUNAGI_USB_CDC
#include "console.hpp"
#endif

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
#if MIZUNAGI_USB_CDC
    Console console(board, usb, playback);
#endif

    board.initialize();
    logging::initialize();
#if MIZUNAGI_USB_CDC
    logging::set_mirror([](std::span<const char> line) { UsbAudio::cdc().mirror(line); });
#endif
    logging::write(logging::Level::info, "boot", "Mizunagi boot, headphone amp %s",
                   settings::amp_enabled ? "enabled" : "disabled");
    leds.initialize();
    if (!usb.start()) {
        board.amp_off();
        logging::write(logging::Level::error, "usb", "Startup failed");
        for (;;) {
            __WFI();
        }
    }

    auto previous_usb = usb.state();
    const char* previous_phase = playback.phase_name();
    std::uint32_t playback_faults = 0;
    std::uint32_t stream_faults = 0;
    std::uint32_t led_errors = 0;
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
        const auto usb_state = usb.state();
        if (usb_state != previous_usb) {
            logging::write(logging::Level::info, "usb", "%s config=%u alt=%u suspend=%u VBUS=%u rate=%lu Hz",
                           usb_state.high_speed ? "high-speed" : "full-speed",
                           unsigned(usb_state.configured), unsigned(usb_state.streaming),
                           unsigned(usb_state.suspended), unsigned(usb_state.vbus),
                           static_cast<unsigned long>(usb_state.rate));
            previous_usb = usb_state;
        }
        const auto* phase = playback.phase_name();
        if (phase != previous_phase) {
            logging::write(logging::Level::debug, "playback", "%s", phase);
            previous_phase = phase;
        }
        if (playback.fault_count() != playback_faults) {
            playback_faults = playback.fault_count();
            logging::write(logging::Level::error, "playback", "%s", playback.fault_reason());
        }
        if (const auto count = counters.stream_faults; count != stream_faults) {
            stream_faults = count;
            logging::write(logging::Level::error, "audio", "Stream faults=%lu", static_cast<unsigned long>(count));
        }
        if (const auto count = counters.led_errors; count != led_errors) {
            led_errors = count;
            logging::write(logging::Level::warning, "led", "DMA faults=%lu", static_cast<unsigned long>(count));
        }
        const auto state = usb.display_state(now);
        leds.service(display.update(now, state.awake, change_mode, state.attenuation, state.muted, state.peak),
                     !state.awake);
#if MIZUNAGI_USB_CDC
        console.service(now);
#endif
        __WFI();
    }
}
