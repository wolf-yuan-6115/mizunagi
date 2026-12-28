#include "usb_hid.hpp"

#include "audio/analysis.hpp"
#include "audio/journal.hpp"
#include "console/console.hpp"
#include "streams.hpp"
#include "settings.hpp"
#include "usb_audio.hpp"

namespace mizunagi::eq {
bool initialize_nor();
bool program(unsigned page, const Page* data);
} // namespace mizunagi::eq

namespace mizunagi::hid {
namespace {

Word generation, deliveries, run;
bool was_ready;
Streams streams;
eq::Journal journal;
eq::Region records{reinterpret_cast<const eq::Page*>(0x601fe000), 32};
#ifdef MIZUNAGI_ITCM
constexpr Byte persistence = 16;
Work saving{};
Word saving_run, started;
bool writable{}, maintenance_fault;

Status save(const Work& work, Report& out, Board& board, Word now)
{
    auto& settings = eq::settings;
    out.put(0, settings.version);
    if (read(work.request.payload()) != settings.version)
        return stale;
    const auto startup = work.request[2] == set_startup ? work.request.payload()[4] : 0;
    if (work.request[2] == set_startup && (!startup || startup > 5))
        return invalid;
    if (startup ? settings.startup == startup : !settings.dirty())
        return ok;
    if (journal.full())
        return storage_busy;
    saving = work;
    saving_run = run;
    started = now;
    if (board.accepting())
        board.suppress(true);
    return pending;
}

void storage(UsbAudio& usb, Board& board, Word now, bool cancel)
{
    if (!saving.ticket) {
        if (!journal.maintenance_needed())
            return;
        const auto state = usb.state();
        if (writable && !cancel && !maintenance_fault && !state.streaming && !state.suspended &&
            !Board::audio_power_state().avcc) {
            maintenance_fault = journal.maintain(records, eq::program) == failed;
        }
        return;
    }
    auto out = saving.request.reply();
    if (cancel || saving_run != run)
        out[3] = interrupted;
    else if (now - started >= 25)
        out[3] = timeout;
    else {
        if (board.accepting() && !board.suppressed())
            return;
        const auto slot = saving.request[2] == set_startup ? saving.request.payload()[4] : 0;
        out[3] = journal.save(records, eq::program, eq::settings, slot);
    }
    board.suppress(false);
    out.put(0, eq::settings.version);
    InterruptGuard guard;
    UsbAudio::mailbox.complete(saving.ticket, out, now);
    saving.ticket = 0;
}
#else
constexpr Byte persistence = 0;
#endif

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
    constexpr Byte built = 15 | persistence;
    Byte available = built & ((state.high_speed && ready) ? 0xff : 0xf3);
#ifdef MIZUNAGI_ITCM
    if (!writable || journal.full() || saving.ticket)
        available &= ~persistence;
#endif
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
        out.put(4, 3, 1);
        out.put(5, 30, 1);
        out.put(6, 96, 1);
        out.put(7, 2, 1);
        out.put(8, 20, 2);
        out.put(10, 20000, 2);
        out.put(12, 300, 2);
        out.put(14, -12000, 2);
        out.put(16, 50, 1);
        out.put(17, 100, 1);
        out.put(18, 100, 1);
        out.put(19, 2, 1);
        out.put(20, 3, 1);
        out.put(21, 1, 1);
        out.put(22, MIZUNAGI_BOARD_QUALIFIED ? built : 0, 1);
        break;
    }
}

} // namespace

void initialize(Word rate)
{
#ifdef MIZUNAGI_ITCM
    writable = eq::initialize_nor();
#endif
    journal.load(records, eq::settings);
    eq::processor.prepare(eq::settings.working, rate, false);
}

void service(UsbAudio& usb, Board& board, Console& console)
{
    Work work;
    bool changed, received;
    {
        InterruptGuard guard;
        changed = generation != UsbAudio::mailbox.generation();
        generation = UsbAudio::mailbox.generation();
        received = UsbAudio::mailbox.take(work);
    }
    const auto now = Board::milliseconds();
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
    const auto measurement = received && work.request[2] >= subscribe;
    streams.expire(measurement ? work.received : now);
#ifdef MIZUNAGI_ITCM
    storage(usb, board, now, changed || (received && !saving.ticket) || usb.pending_reset() != ResetTarget::none);
#endif
    if (received && usb.pending_reset() == ResetTarget::none) {
        auto out = work.request.reply();
        switch (work.request[2]) {
        case caps:
            capabilities(out, usb.state(), board.data_ready());
            break;
        case diagnostic:
            out[3] = console.diagnostic(work, out, now);
            break;
        case save_profile:
        case set_startup:
#ifdef MIZUNAGI_ITCM
            out[3] = !writable ? unavailable : saving.ticket ? busy : save(work, out, board, now);
#else
            out[3] = unavailable;
#endif
            break;
        case eq_state:
        case read_profile:
        case select_profile:
        case preview:
#ifdef MIZUNAGI_ITCM
            if (saving.ticket && work.request[2] >= select_profile) {
                out[3] = busy;
                break;
            }
#endif
            out[3] = eq::command(work.request, out, usb.state().rate, board.accepting());
            if (work.request[2] == eq_state) {
                out.put(25, journal.blank() | journal.recovered() << 1 | journal.full() << 2, 1);
                out.put(26, streams.drops());
                out.put(30, analysis::capture.drops());
                out.put(34, analysis::analyzer.missed());
            }
            break;
        case subscribe:
        case ping:
        case unsubscribe:
        case release:
        case once:
            out[3] = streams.command(work.request, out, work.received, usb.state().high_speed, ready);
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
    if (measurement)
        streams.expire(Board::milliseconds());
    auto& analyzer = analysis::analyzer;
    auto& capture = analysis::capture;
    const auto reset = analyzer.configure(streams, ready ? request.rate->hz : 0, now);
    if (reset) {
        const auto sources = streams.source(0) | streams.source(1) << 1;
        InterruptGuard guard;
        capture.configure(analyzer.active(), sources, reset);
    }
    if (!ready) {
        for (unsigned i = 0; i < 2; ++i)
            if ((reset & streams.demand()) & (1u << i))
                streams.publish(i, now, 0, {});
    }
    if (analyzer.vu_due(now)) {
        analysis::Statistics stats;
        {
            InterruptGuard guard;
            stats = capture.take();
        }
        analyzer.vu(streams, stats, now);
    }
    analyzer.service(streams, now);
    poll_input(usb);
}
} // namespace mizunagi::hid
