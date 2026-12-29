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

#pragma once

#include "protocol.hpp"

namespace mizunagi::hid {

class Streams {
public:
    static constexpr Word heartbeat_ms = 500, ttl = 3 * heartbeat_ms;
    Status command(const Report& request, Report& response, Word now, bool high_speed, bool pcm);
    void expire(Word now);
    void reset();
    void discontinuity();
    Byte demand() const;
    Byte sources() const { return (source(0) | source(1) << 1) & demand(); }
    Byte source(unsigned i) const { return stream_[i].source; }
    Word epoch(unsigned i) const { return stream_[i].epoch; }
    Word drops() const { return dropped_; }
    Word owner() const { return owner_; }
    bool capture(unsigned i) const;
    bool subscribed(unsigned i) const { return stream_[i].subscribed; }
    void publish(unsigned i, Word now, Byte flags, std::span<const Byte> levels);
    const Report* next();
    void delivered();
    bool sending() const { return sending_ < 2; }
    void retry() { sending_ = 2; }

private:
    struct Stream {
        bool subscribed{}, once{}, queued{};
        Byte source{}, part{};
        Word renewed{}, requested{}, target{}, sequence{}, epoch{};
        Report packets[2]{};
    } stream_[2];
    void invalidate(unsigned i);
    Word owner_{}, issued_{}, dropped_{};
    unsigned sending_{2}, preferred_{};
};
} // namespace mizunagi::hid
