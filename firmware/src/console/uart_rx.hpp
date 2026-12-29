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

#include "common/byte_queue.hpp"

namespace mizunagi {

class UartRx {
public:
    void lose_data() { discarding_ = true; }

    void receive(char byte)
    {
        if (!discarding_) {
            discarding_ = !bytes_.write({&byte, 1});
        } else if (byte == '\r' || byte == '\n') {
            // Invalidate any queued prefix and end it at a known delimiter.
            constexpr std::array invalid_line{'\0', '\n'};
            discarding_ = !bytes_.write(invalid_line);
        }
    }

    bool read(char& byte) { return bytes_.pop(byte); }

private:
    ByteQueue<256> bytes_;
    bool discarding_{};
};

} // namespace mizunagi
