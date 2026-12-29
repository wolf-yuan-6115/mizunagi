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

#include "analysis.hpp"
#include <cmath>

namespace mizunagi::analysis {
namespace {
__attribute__((section(".dma"))) Block queue[4];
}
Capture capture;

void Capture::configure(Byte mask, Byte sources, Byte reset)
{
    enabled_ = mask;
    post_ = sources;
    if (reset & 1)
        stats_ = {};
    if (reset & 2)
        discard();
}

void Capture::push(std::span<const StereoFrame> pcm, Byte source, Byte clipped)
{
    const auto selected = enabled_ & (source ? post_ : ~post_);
    if (!selected || pcm.empty())
        return;
    // Reserve before reading PCM so both meters share a single pass over
    // non-cacheable DMA memory. Never use nano libc's bytewise memmove here.
    Block* block = nullptr;
    const auto head = head_.load(std::memory_order_relaxed);
    if (selected & 2) {
        if (head - tail_.load(std::memory_order_acquire) < std::size(queue))
            block = &queue[head % std::size(queue)];
        else
            dropped_.fetch_add(1, std::memory_order_relaxed);
    }

    auto normalized = [](StereoFrame f) -> Pair { return {f.left * 0x1p-31f, f.right * 0x1p-31f}; };
    if (selected & 1) {
        float l = 0, r = 0, pl = 0, pr = 0;
        for (unsigned i = 0; i < pcm.size(); ++i) {
            const auto x = normalized(pcm[i]);
            if (block)
                block->pcm[i] = x;
            l += x.l * x.l;
            r += x.r * x.r;
            pl = std::max(pl, std::abs(x.l));
            pr = std::max(pr, std::abs(x.r));
        }
        stats_.samples += pcm.size();
        stats_.squares[0] += l;
        stats_.squares[1] += r;
        stats_.peaks[0] = std::max(stats_.peaks[0], pl);
        stats_.peaks[1] = std::max(stats_.peaks[1], pr);
        stats_.clips |= clipped | (pl >= 1.f) | ((pr >= 1.f) << 1);
    } else if (block) {
        for (unsigned i = 0; i < pcm.size(); ++i)
            block->pcm[i] = normalized(pcm[i]);
    }
    if (block) {
        block->count = pcm.size();
        head_.store(head + 1, std::memory_order_release);
    }
}

Statistics Capture::take()
{
    auto result = stats_;
    stats_ = {};
    return result;
}
const Block* Capture::front() const
{
    const auto tail = tail_.load();
    if (tail == head_.load(std::memory_order_acquire))
        return nullptr;
    return &queue[tail % std::size(queue)];
}
void Capture::pop()
{
    tail_.fetch_add(1, std::memory_order_release);
}
} // namespace mizunagi::analysis
