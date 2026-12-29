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

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <span>

namespace mizunagi {

// Single producer and consumer. Reset only while both are quiescent.
template <std::uint32_t Capacity>
class ByteQueue {
public:
    static_assert(Capacity && (Capacity & (Capacity - 1)) == 0);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);

    bool write(std::span<const char> data)
    {
        const auto write = write_.load(std::memory_order_relaxed);
        const auto read = read_.load(std::memory_order_acquire);
        if (data.size() > Capacity - (write - read)) {
            return false;
        }
        if (!data.empty()) {
            const auto index = write & (Capacity - 1);
            const auto first = std::min<std::size_t>(data.size(), Capacity - index);
            std::memcpy(bytes_.data() + index, data.data(), first);
            if (first < data.size()) {
                std::memcpy(bytes_.data(), data.data() + first, data.size() - first);
            }
            write_.store(write + data.size(), std::memory_order_release);
        }
        return true;
    }

    std::size_t peek(std::span<char> output) const
    {
        const auto read = read_.load(std::memory_order_relaxed);
        const auto write = write_.load(std::memory_order_acquire);
        const auto count = std::min<std::size_t>(output.size(), write - read);
        if (count) {
            const auto index = read & (Capacity - 1);
            const auto first = std::min<std::size_t>(count, Capacity - index);
            std::memcpy(output.data(), bytes_.data() + index, first);
            if (first < count) {
                std::memcpy(output.data() + first, bytes_.data(), count - first);
            }
        }
        return count;
    }

    void consume(std::size_t count)
    {
        read_.store(read_.load(std::memory_order_relaxed) + count, std::memory_order_release);
    }

    bool pop(char& byte)
    {
        if (peek({&byte, 1}) == 0) {
            return false;
        }
        consume(1);
        return true;
    }

    std::size_t free() const
    {
        const auto read = read_.load(std::memory_order_acquire);
        return Capacity - (write_.load(std::memory_order_acquire) - read);
    }

    bool empty() const { return free() == Capacity; }

    void reset()
    {
        read_.store(0, std::memory_order_relaxed);
        write_.store(0, std::memory_order_relaxed);
    }

private:
    std::array<char, Capacity> bytes_{};
    std::atomic<std::uint32_t> read_{};
    std::atomic<std::uint32_t> write_{};
};

} // namespace mizunagi
