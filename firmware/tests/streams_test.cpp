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

#include "usb/streams.hpp"
#include <cassert>
namespace mizunagi::tests {
void test_streams()
{
    using namespace hid;
    Streams streams;
    Report out;
    auto send = [&](Byte op, Word owner, Byte mask, Byte sources, Word now) {
        Report r{feature, revision, op, 0, 1};
        write(r.data() + 8, owner);
        if (op != release)
            r.put(0, mask, 1);
        if (op == subscribe || op == once)
            r.put(1, sources, 1);
        out = r.reply();
        assert(r.validate() == ok);
        return streams.command(r, out, now, true, true);
    };
    assert(send(subscribe, 0, 3, 2, 0) == ok);
    const auto id = out.session();
    assert(id && streams.source(1) == 1);
    assert(send(once, 0, 2, 0, 1) == busy);
    assert(send(once, id, 2, 0, 2) == busy);
    assert(send(ping, id, 1, 0, 1000) == ok);
    assert(send(ping, id, 2, 0, 1500) == expired && streams.demand() == 1);
    streams.expire(2500);
    assert(!streams.owner());
    assert(send(once, 0, 2, 0, 3000) == ok);
    auto newer = out.session();
    assert(newer != id && send(release, id, 0, 0, 3001) == expired);
    std::array<Byte, 96> data{};
    data[48] = 31;
    streams.publish(1, 3003, 1, data);
    assert(!streams.capture(1));
    assert(streams.next()->at(2) == 0);
    streams.delivered();
    data[48] = 87;
    streams.publish(1, 3005, 1, data);
    assert(streams.next()->at(16) == 31);
    streams.delivered();
    assert(!streams.owner() && !streams.next());
    assert(send(subscribe, 0, 3, 0, 0xffffff00) == ok);
    auto owner = out.session();
    streams.expire(500);
    assert(streams.demand() == 3);
    for (unsigned i = 0; i < 30; ++i) {
        streams.publish(0, i, 1, {});
        streams.publish(1, i, 1, data);
        for (unsigned part = 0; part < 3; ++part) {
            assert(streams.next());
            streams.delivered();
        }
        assert(!streams.next());
    }
    assert(send(ping, owner, 3, 0, 1244) == expired);
    assert(send(subscribe, 0, 1, 1, 1300) == ok);
    owner = out.session();
    streams.publish(0, 1301, 1, {});
    assert(send(once, owner, 1, 1, 1302) == ok);
    assert(streams.next());
    streams.delivered();
    assert(send(unsubscribe, owner, 1, 0, 1303) == ok && streams.capture(0));
    streams.expire(2802);
    assert(!streams.demand());
    // A source swap or disconnect invalidates a partially transmitted frame.
    assert(send(subscribe, 0, 3, 0, 3000) == ok);
    owner = out.session();
    streams.publish(1, 3001, 1, data);
    assert(streams.next() && streams.sending());
    streams.delivered();
    assert(send(subscribe, owner, 2, 2, 3002) == ok && !streams.next());
    assert(streams.source(1) == 1 && streams.source(0) == 0);
    streams.publish(1, 3003, 1, data);
    assert(streams.next());
    streams.reset();
    assert(!streams.owner() && !streams.sending() && !streams.next());
    assert(send(ping, owner, 1, 0, 3004) == expired);
}
} // namespace mizunagi::tests
