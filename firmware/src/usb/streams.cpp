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

#include "streams.hpp"

#include <algorithm>

namespace mizunagi::hid {
Byte Streams::demand() const
{
    return (stream_[0].subscribed || stream_[0].once) | ((stream_[1].subscribed || stream_[1].once) << 1);
}

void Streams::invalidate(unsigned i)
{
    auto& s = stream_[i];
    ++s.epoch;
    s.queued = false;
    s.part = 0;
    if (sending_ == i)
        retry();
}

void Streams::discontinuity()
{
    for (unsigned i = 0; i < 2; ++i) {
        invalidate(i);
        stream_[i].once = false;
    }
    if (!demand())
        owner_ = 0;
}

void Streams::reset()
{
    for (auto& s : stream_)
        s.subscribed = false;
    discontinuity();
}

void Streams::expire(Word now)
{
    for (unsigned i = 0; i < 2; ++i) {
        auto& s = stream_[i];
        const bool active = s.subscribed || s.once;
        if (now - s.renewed >= ttl)
            s.subscribed = false;
        if (now - s.requested >= ttl)
            s.once = false;
        if (active && !s.subscribed && !s.once)
            invalidate(i);
    }
    if (!demand())
        owner_ = 0;
}

Status Streams::command(const Report& r, Report& out, Word now, bool high_speed, bool pcm)
{
    expire(now);
    const auto op = r.opcode();
    const bool start = op == subscribe || op == once;
    const Byte mask = r.payload()[0], requested_sources = r.payload()[1];
    if (op != release && (!mask || mask > 3 || (requested_sources & ~mask)))
        return invalid;
    if (!high_speed)
        return unavailable;
    if (!r.session()) {
        if (!start)
            return expired;
        if (owner_)
            return busy;
    } else if (r.session() != owner_)
        return expired;
    if (op == once && !pcm)
        return unavailable;
    if (op == release) {
        reset();
        return ok;
    }
    // Validate the entire mask before changing either stream.
    for (unsigned i = 0; i < 2; ++i) {
        if (!(mask & (1u << i)))
            continue;
        const auto& s = stream_[i];
        if (op == ping && !s.subscribed)
            return expired;
        if (start && (s.once || (op == once && s.subscribed)) && s.source != ((requested_sources >> i) & 1))
            return busy;
        if (op == once && s.once)
            return busy;
    }
    if (!owner_) {
        if (!++issued_)
            ++issued_;
        owner_ = issued_;
    }
    write(out.data() + 8, owner_);
    for (unsigned i = 0; i < 2; ++i) {
        auto& s = stream_[i];
        if (!(mask & (1u << i)))
            continue;
        if (op == unsubscribe) {
            s.subscribed = false;
            if (!s.once)
                invalidate(i);
        } else if (op == ping) {
            s.renewed = now;
        } else {
            const Byte source = (requested_sources >> i) & 1;
            if (!(s.subscribed || s.once) || source != s.source)
                invalidate(i);
            s.source = source;
            if (op == once) {
                s.once = true;
                s.requested = now;
                s.target = s.sequence + 1;
                out.put(4 + i * 4, s.target);
            } else {
                s.subscribed = true;
                s.renewed = now;
            }
        }
    }
    if (!demand())
        owner_ = 0;
    out.put(0, demand(), 1);
    out.put(1, sources(), 1);
    out.put(2, ttl, 2);
    out[15] = pcm;
    return ok;
}

bool Streams::capture(unsigned i) const
{
    const auto& s = stream_[i];
    return s.subscribed || (s.once && s.target != s.sequence);
}

void Streams::publish(unsigned i, Word now, Byte flags, std::span<const Byte> levels)
{
    auto& s = stream_[i];
    if (!(demand() & (1u << i)) || levels.size() > (i + 1) * 48)
        return;
    if (s.queued) {
        ++dropped_;
        if (s.part || i == sending_ || s.once)
            return;
    }
    if (s.once && !(flags & levels_valid))
        return;
    ++s.sequence;
    for (unsigned part = 0; part <= i; ++part) {
        auto& packet = s.packets[part];
        packet = {i == 0 ? vu_report_id : spectrum_report_id, s.source, Byte(part), flags};
        write(packet.data() + 4, owner_);
        write(packet.data() + 8, s.sequence);
        write(packet.data() + 12, now);
        const auto n = std::min<std::size_t>(48, levels.size());
        std::copy_n(levels.begin(), n, packet.payload());
        levels = levels.subspan(n);
    }
    s.queued = true;
}

const Report* Streams::next()
{
    if (sending())
        return nullptr;
    for (unsigned j = 0; j < 2; ++j) {
        const auto i = preferred_ ^ j;
        auto& s = stream_[i];
        if (s.queued) {
            sending_ = i;
            return &s.packets[s.part];
        }
    }
    return nullptr;
}

void Streams::delivered()
{
    if (!sending())
        return;
    auto& s = stream_[sending_];
    if (s.part == sending_) {
        s.queued = false;
        s.part = 0;
        preferred_ = sending_ ^ 1;
        if (s.once && s.target == s.sequence) {
            s.once = false;
            if (!s.subscribed)
                invalidate(preferred_ ^ 1);
        }
        if (!demand())
            owner_ = 0;
    } else {
        ++s.part;
        preferred_ = sending_;
    }
    retry();
}
} // namespace mizunagi::hid
