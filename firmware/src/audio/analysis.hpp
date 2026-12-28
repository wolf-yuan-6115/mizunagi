#pragma once

#include "audio.hpp"
#include "usb/streams.hpp"

namespace mizunagi::analysis {
using hid::Byte;
using hid::Word;
constexpr unsigned frames_per_second = 30, spectrum_bands = 96, rms_ms = 300;

struct Statistics {
    Word samples{};
    float squares[2]{}, peaks[2]{};
    Byte clips{};
};
struct Pair {
    float l, r;
};
struct Block {
    Pair pcm[max_block_frames];
    unsigned count;
};

// Single producer in the refill interrupt, single foreground consumer.
class Capture {
public:
    bool enabled() const { return enabled_ != 0; }
    void push(std::span<const StereoFrame> pcm, Byte source, Byte clipped = 0);
    // Configure and take levels under the board interrupt guard.
    void configure(Byte mask, Byte sources, Byte reset);
    Statistics take();
    const Block* front() const;
    void pop();
    void discard() { tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release); }
    Word drops() const { return dropped_.load(); }

private:
    Byte enabled_{}, post_{};
    Statistics stats_{};
    std::atomic<Word> head_{}, tail_{}, dropped_{};
};

extern Capture capture;

class Analyzer {
public:
    Byte active() const { return active_; }
    Byte configure(const hid::Streams& streams, Word rate, Word now);
    bool vu_due(Word now);
    void vu(hid::Streams& streams, Statistics stats, Word now);
    void service(hid::Streams& streams, Word now);
    Word missed() const { return missed_; }

private:
    void reset_spectrum(Word rate);
    void ingest(const Block& block);
    void transform(unsigned level);
    struct Timer {
        Word start{}, frames{};
        bool due(Word now, Word& missed);
    } timers_[2];
    bool received_{};
    Word epochs_[2]{}, rate_{}, missed_{}, dropped_{}, frame_time_{}, fill_{};
    Byte active_{}, level_{9};
    float smooth_[2]{};
    std::array<Byte, spectrum_bands> levels_{};
};
extern Analyzer analyzer;
} // namespace mizunagi::analysis
