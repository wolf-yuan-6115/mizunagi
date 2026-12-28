#include "control.hpp"
#include "settings.hpp"

namespace mizunagi::hid {
namespace {

Word generation;

void capabilities(Report& out, UsbState state, bool ready)
{
    constexpr Byte built = 1;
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
        for (unsigned i = 0; i < sizeof(build); ++i) out.put(12+i, build[i], 1);
        break;
    }
    case 1:
        for (unsigned i = 0; i < rates.size(); ++i) out.put(i*4, rates[i].hz);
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
    if (changed) console.disconnect_hid();
    if (!received || usb.pending_reset() != ResetTarget::none) return;

    auto out = work.request.reply();
    switch (work.request[2]) {
    case caps: capabilities(out, usb.state(), board.data_ready()); break;
    case diagnostic: out[3] = console.diagnostic(work, out, now); break;
    default: out[3] = unsupported; break;
    }
    if (out[3] != pending) {
        InterruptGuard guard;
        UsbAudio::mailbox.complete(work.ticket, out, now);
    }
}
} // namespace mizunagi::hid
