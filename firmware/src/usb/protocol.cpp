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

#include "protocol.hpp"

#include <algorithm>

namespace mizunagi::hid {
namespace {
bool retain_result(const Report& r)
{
    return (r.opcode() == diagnostic && r.page() >= 3 && r.page() <= 6) ||
           r.opcode() == save_profile || r.opcode() == set_startup;
}
} // namespace

Report Report::reply(Status s) const
{
    Report out{feature, revision, (*this)[2], s};
    write(out.data() + 4, id());
    write(out.data() + 8, session());
    out[13] = (*this)[13];
    out[14] = 1;
    return out;
}

Status Report::validate() const
{
    if ((*this)[1] != revision)
        return unsupported;
    const auto length = (*this)[12], page = (*this)[13];
    if (!id() || (*this)[3] || length > 48 || (*this)[14] || (*this)[15] ||
        std::any_of(payload() + length, end(), [](Byte b) { return b != 0; }))
        return invalid;
    const auto op = opcode();
    if (op < subscribe && session())
        return invalid;
    if (page && op != caps && op != diagnostic && op != read_profile)
        return invalid;
    switch (op) {
    case caps:
        return !length && page < 3 ? ok : invalid;
    case diagnostic:
        return !length && page < 8 ? ok : invalid;
    case result:
    case save_profile:
        return length == 4 ? ok : invalid;
    case eq_state:
    case release:
        return !length ? ok : invalid;
    case read_profile:
        return length == 1 && page < 2 ? ok : invalid;
    case select_profile:
    case set_startup:
        return length == 5 ? ok : invalid;
    case preview:
        return length == 8 || length == 13 ? ok : invalid;
    case subscribe:
    case once:
        return length == 2 ? ok : invalid;
    case ping:
    case unsubscribe:
        return length == 1 ? ok : invalid;
    default:
        return unsupported;
    }
}

const Report& Mailbox::response()
{
    const auto ticket = lookup_ ? lookup_ : current_;
    if (ticket && response_[3] != pending) {
        for (auto& e : entries_)
            if (e.work.ticket == ticket)
                e.unread = false;
    }
    return response_;
}

void Mailbox::reset()
{
    ++generation_;
    lookup_ = current_ = queued_ = 0;
    for (auto& e : entries_)
        e.work.ticket = 0;
    response_ = {feature, revision};
}

bool Mailbox::submit(std::span<const Byte> bytes, Word now)
{
    if (bytes.size() != report_bytes || bytes[0] != feature)
        return false;
    Report r;
    std::copy(bytes.begin(), bytes.end(), r.begin());
    lookup_ = current_ = 0;
    const auto status = r.validate();
    response_ = r.reply(status);
    if (status != ok)
        return true;
    Entry* found = nullptr;
    for (auto& e : entries_) {
        if (!e.work.ticket || (e.reply[3] != pending && now - e.updated >= 5000))
            continue;
        if (e.work.request.id() == r.id()) {
            if (e.work.request != r)
                response_[3] = conflict;
            else {
                current_ = e.work.ticket;
                response_ = e.reply;
            }
            return true;
        }
        if (r.opcode() == result && e.work.ticket == read(r.payload()))
            found = &e;
    }
    if (r.opcode() == result) {
        if (!found)
            response_[3] = expired;
        else {
            lookup_ = found->work.ticket;
            response_ = found->reply;
            response_[2] = result;
            write(response_.data() + 4, r.id());
        }
        return true;
    }
    if (!queued_) {
        const bool slow = retain_result(r);
        for (unsigned i = 0; i < std::size(entries_); ++i) {
            auto& e = entries_[cursor_++ % std::size(entries_)];
            // Reserve two rotating entries for regular traffic even if a
            // client stops collecting completed slow operations.
            if (slow && &e >= entries_ + std::size(entries_) - 2)
                continue;
            const bool retained = e.unread && now - e.updated < 5000;
            if (e.work.ticket && (e.reply[3] == pending || retained))
                continue;
            if (!++next_)
                ++next_;
            queued_ = current_ = next_;
            response_[3] = pending;
            response_.put(0, next_);
            e = {{r, next_, now}, response_, now};
            return true;
        }
    }
    response_[3] = busy;
    return true;
}

bool Mailbox::take(Work& work)
{
    if (!queued_)
        return false;
    for (const auto& e : entries_) {
        if (e.work.ticket == queued_) {
            work = e.work;
            queued_ = 0;
            return true;
        }
    }
    return false;
}

void Mailbox::complete(Word ticket, const Report& reply, Word now)
{
    for (auto& e : entries_) {
        if (ticket && e.work.ticket == ticket) {
            e.reply = reply;
            e.unread = retain_result(reply);
            e.updated = now;
            if (ticket == current_)
                response_ = reply;
            return;
        }
    }
}
} // namespace mizunagi::hid
