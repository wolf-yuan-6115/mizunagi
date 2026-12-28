#include "analysis.hpp"
#include <cmath>

namespace mizunagi::analysis
{
namespace
{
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
        tail_.store(head_.load());
}

void Capture::push(std::span<const StereoFrame> pcm, Byte source, Byte clipped)
{
    const auto selected = enabled_ & (source ? post_ : ~post_);
    if (!selected || pcm.empty())
        return;
    if (selected & 1) {
        float l = 0, r = 0, pl = 0, pr = 0;
        for (const auto& f : pcm) {
            const float x = f.left * 0x1p-31f, y = f.right * 0x1p-31f;
            l += x * x;
            r += y * y;
            pl = std::max(pl, std::abs(x));
            pr = std::max(pr, std::abs(y));
        }
        stats_.samples += pcm.size();
        stats_.squares[0] += l;
        stats_.squares[1] += r;
        stats_.peaks[0] = std::max(stats_.peaks[0], pl);
        stats_.peaks[1] = std::max(stats_.peaks[1], pr);
        stats_.clips |= clipped | (pl >= 1.f) | ((pr >= 1.f) << 1);
    }
    if (selected & 2) {
        const auto head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) >= std::size(queue)) {
            dropped_.fetch_add(1);
            return;
        }
        auto& block = queue[head % std::size(queue)];
        std::ranges::copy(pcm, block.pcm);
        block.count = pcm.size();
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
