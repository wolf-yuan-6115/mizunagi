/*
 * Mizunagi firmware and web app for the USB-C headphone DAC
 * Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "control.hpp"

#include "audio/analysis.hpp"
#include "board/nor.hpp"
#include "capabilities.hpp"
#include "console/console.hpp"
#include "settings.hpp"
#include "usb_audio.hpp"

namespace mizunagi::hid {
namespace {

constexpr Capabilities capabilities{
    .identity = settings::identity,
    .rate_mask = settings::rate_mask,
    .amp_enabled = settings::amp_enabled,
    .qualified = MIZUNAGI_BOARD_QUALIFIED,
    .supports_writes = nor::supports_writes,
};

void complete(const Work& work, Report& reply, Status status, Word now)
{
    reply[3] = status;
    InterruptGuard guard;
    UsbAudio::mailbox.complete(work.ticket, reply, now);
}

} // namespace

void Control::initialize()
{
    writer_ = nor::initialize_writer();
    journal_.load(nor::records(), eq::settings);
    eq::processor.prepare(eq::settings.working, usb_.state().rate, false);
}

void Control::service()
{
    Work work;
    bool changed, received;
    Word now;
    {
        InterruptGuard guard;
        changed = usb_generation_ != UsbAudio::mailbox.generation();
        usb_generation_ = UsbAudio::mailbox.generation();
        received = UsbAudio::mailbox.take(work);
        now = Board::milliseconds();
    }
    const bool resetting = usb_.pending_reset() != ResetTarget::none;
    if (changed || resetting) {
        console_.disconnect_hid();
        streams_.reset();
    }

    const auto playback = usb_.request();
    const Word rate = playback.rate && board_.data_ready() ? playback.rate->hz : 0;
    const bool new_session = playback_session_ != playback.session;
    if (new_session || rate != pcm_rate_) {
        streams_.discontinuity();
        playback_session_ = playback.session;
        pcm_rate_ = rate;
    }

    if (save_)
        service_save(now, changed || resetting || new_session);
    else if (!received && !changed && !resetting)
        maintain_storage();

    if (received && !resetting) {
        auto reply = work.request.reply();
        const auto status = dispatch(work, reply, now);
        if (status != pending)
            complete(work, reply, status, now);
    }

    // Stream commands first check expiry at USB receipt time. A ping that
    // arrived on time must still count if foreground work delayed dispatch.
    streams_.expire(now);
    service_measurements(now);
    poll_input();
}

Status Control::dispatch(const Work& work, Report& reply, Word now)
{
    const auto& request = work.request;
    switch (request.opcode()) {
    case caps:
        capabilities.encode(reply, {
            .high_speed = usb_.state().high_speed,
            .pcm_ready = pcm_rate_ != 0,
            .can_save = writer_ && !journal_.full() && !save_,
        });
        return ok;
    case diagnostic:
        return console_.diagnostic(work, reply, now);
    case save_profile:
    case set_startup:
        return begin_save(work, reply, now);
    case eq_state:
        reply.put(25, journal_.blank() | journal_.recovered() << 1 | journal_.full() << 2, 1);
        reply.put(26, streams_.drops());
        reply.put(30, analysis::capture.drops());
        reply.put(34, analysis::analyzer.missed());
        return eq::command(request, reply, usb_.state().rate, board_.accepting());
    case select_profile:
    case preview:
        if (save_)
            return busy;
        [[fallthrough]];
    case read_profile:
        return eq::command(request, reply, usb_.state().rate, board_.accepting());
    case subscribe:
    case ping:
    case unsubscribe:
    case release:
    case once:
        return streams_.command(request, reply, work.received, usb_.state().high_speed, pcm_rate_ != 0);
    default:
        return unsupported;
    }
}

Status Control::begin_save(const Work& work, Report& reply, Word now)
{
    if (!writer_)
        return unavailable;
    if (save_)
        return busy;

    const auto& settings = eq::settings;
    reply.put(0, settings.version);
    const auto* payload = work.request.payload();
    if (read(payload) != settings.version)
        return stale;

    Byte slot = 0;
    if (work.request.opcode() == set_startup) {
        slot = payload[4];
        if (!slot || slot > eq::profile_count)
            return invalid;
        if (slot == settings.startup)
            return ok;
    } else if (!settings.dirty()) {
        return ok;
    }
    if (journal_.full())
        return storage_busy;

    save_ = PendingSave{work, now, slot};
    if (board_.accepting())
        board_.suppress(true);
    return pending;
}

void Control::service_save(Word now, bool cancel)
{
    constexpr Word suppression_timeout_ms = 25;
    Status status;
    if (cancel)
        status = interrupted;
    else if (now - save_->started >= suppression_timeout_ms)
        status = timeout;
    else if (board_.accepting() && !board_.suppressed())
        return;
    else
        status = journal_.save(nor::records(), writer_, eq::settings, save_->startup_slot);

    board_.suppress(false);
    auto reply = save_->work.request.reply();
    reply.put(0, eq::settings.version);
    complete(save_->work, reply, status, now);
    save_.reset();
}

void Control::maintain_storage()
{
    if (!writer_ || maintenance_fault_ || !journal_.maintenance_needed())
        return;
    const auto state = usb_.state();
    if (!state.alternate && !state.suspended && !Board::audio_power_state().avcc)
        maintenance_fault_ = journal_.maintain(nor::records(), writer_) == failed;
}

void Control::service_measurements(Word now)
{
    auto& analyzer = analysis::analyzer;
    auto& capture = analysis::capture;
    const auto reset = analyzer.configure(streams_, pcm_rate_, now);
    if (reset) {
        const auto sources = streams_.sources();
        InterruptGuard guard;
        capture.configure(analyzer.active(), sources, reset);
    }
    if (!pcm_rate_) {
        const auto unavailable_streams = reset & streams_.demand();
        for (unsigned i = 0; i < 2; ++i)
            if (unavailable_streams & (1u << i))
                streams_.publish(i, now, 0, {});
        return;
    }
    if (analyzer.vu_due(now)) {
        analysis::Statistics stats;
        {
            InterruptGuard guard;
            stats = capture.take();
        }
        analyzer.vu(streams_, stats, now);
    }
    analyzer.service(streams_, now);
}

void Control::poll_input()
{
    if (!streams_.sending() && usb_.input_pending())
        usb_.cancel_input();
    if (usb_.input_pending())
        return;
    if (streams_.sending()) {
        if (deliveries_ != usb_.deliveries())
            streams_.delivered();
        else
            streams_.retry();
    }
    deliveries_ = usb_.deliveries();
    if (auto* report = streams_.next()) {
        if (!usb_.send_input(*report, usb_generation_))
            streams_.retry();
    }
}

} // namespace mizunagi::hid
