#include "audio/equalizer.hpp"
#include "control.hpp"
#include "streams.hpp"
#include "settings.hpp"

namespace mizunagi::hid
{
namespace
{

Word generation, deliveries, run;
bool was_ready;
Streams streams;

void poll_input(UsbAudio& usb)
{
    if (!streams.sending() && usb.input_pending())
        usb.cancel_input();
    if (usb.input_pending())
        return;
    if (streams.sending()) {
        if (deliveries != usb.deliveries())
            streams.delivered();
        else
            streams.retry();
    }
    deliveries = usb.deliveries();
    if (auto* report = streams.next()) {
        if (!usb.send_input(*report, generation))
            streams.retry();
    }
}

void capabilities(Report& out, UsbState state, bool ready)
{
    constexpr Byte built = 3;
    const Byte available = built & ((state.high_speed && ready) ? 0xff : 0xf3);
    out[14] = 3;
    switch (out[13]) {
    case 0: {
        out.put(0, built, 1);
        out.put(1, available, 1);
        out.put(2, state.high_speed, 1);
        out.put(3, MIZUNAGI_USB_CDC, 1);
        out.put(4, settings::rate_mask, 1);
        out.put(5, report_bytes, 1);
        out.put(6, revision, 1);
        out.put(7, settings::amp_enabled, 1);
        out.put(8, settings::identity.vid, 2);
        out.put(10, settings::identity.pid, 2);
        constexpr char build[] = "Mizunagi " __DATE__ " " __TIME__;
        for (unsigned i = 0; i < sizeof(build); ++i)
            out.put(12 + i, build[i], 1);
        break;
    }
    case 1:
        for (unsigned i = 0; i < rates.size(); ++i)
            out.put(i * 4, rates[i].hz);
        out.put(32, 5, 1);
        out.put(33, 10, 1);
        out.put(34, 63, 1);
        out.put(35, 10, 1);
        out.put(36, 20, 2);
        out.put(38, 20000, 2);
        out.put(40, 1000, 2);
        out.put(42, 1200, 2);
        out.put(44, -3000, 2);
        out.put(46, 600, 2);
        break;
    case 2:
        out.put(0, 500, 2);
        out.put(2, 1500, 2);
        break;
    }
}

} // namespace

void service(UsbAudio& usb, Board& board, Console& console, Word now)
{
    Work work;
    bool changed, received;
    {
        InterruptGuard guard;
        changed = generation != UsbAudio::mailbox.generation();
        generation = UsbAudio::mailbox.generation();
        received = UsbAudio::mailbox.take(work);
    }
    if (changed || usb.pending_reset() != ResetTarget::none) {
        console.disconnect_hid();
        streams.reset();
    }
    const auto request = usb.request();
    const bool ready = request.rate && board.data_ready();
    if (run != request.session || was_ready != ready) {
        streams.discontinuity();
        was_ready = ready;
        run = request.session;
    }
    streams.expire(now);
    if (received && usb.pending_reset() == ResetTarget::none) {
        auto out = work.request.reply();
        switch (work.request[2]) {
        case caps:
            capabilities(out, usb.state(), board.data_ready());
            break;
        case diagnostic:
            out[3] = console.diagnostic(work, out, now);
            break;
        case eq_state:
        case read_profile:
        case select_profile:
        case preview:
            out[3] = eq::command(work.request, out, usb.state().rate, board.accepting());
            break;
        case subscribe:
        case ping:
        case unsubscribe:
        case release:
        case once:
            out[3] = streams.command(work.request, out, now, usb.state().high_speed, ready);
            break;
        default:
            out[3] = unsupported;
            break;
        }
        if (out[3] != pending) {
            InterruptGuard guard;
            UsbAudio::mailbox.complete(work.ticket, out, now);
        }
    }
    poll_input(usb);
}
} // namespace mizunagi::hid
