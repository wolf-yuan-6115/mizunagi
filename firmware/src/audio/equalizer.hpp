#pragma once

#include "audio.hpp"
#include "usb/protocol.hpp"

namespace mizunagi::eq {
using hid::Byte;
using hid::Word;

enum Filter : Byte { peak, low_shelf, high_shelf, low_pass, high_pass, notch };
struct Band {
    Filter type{};
    Byte enabled{};
    std::uint16_t hz{1000}, q{100};
    std::int16_t gain{};
    bool valid() const;
    void encode(Byte* dest) const;
    static Band decode(const Byte* p);
    bool operator==(const Band&) const = default;
};

struct Profile {
    std::array<Band, 10> bands{};
    Byte manual{};
    std::int16_t gain{};
    bool valid() const;
    bool operator==(const Profile&) const = default;
};

struct Settings {
    Profile slots[5]{}, working{};
    Byte active{1}, startup{1};
    Word version{1};
    bool dirty() const { return working != slots[active - 1]; }
};

class Processor {
public:
    bool prepare(const Profile& profile, Word rate, bool live);
    void process(std::span<StereoFrame> samples);
    int gain() const { return gain_; }
    Word clips(unsigned channel) const { return clips_[channel].load(std::memory_order_relaxed); }
    Word faults() const { return faults_.load(std::memory_order_relaxed); }
    bool changing() const { return transition_.load(std::memory_order_acquire) != idle; }

private:
    struct State {
        float band, low;
    };
    struct Section {
        float a1, a2, a3, m0, m1, m2;
        State l, r;
    };
    struct Bank {
        Section filters[10];
        unsigned count;
        float scale;
    } banks_[2]{};
    struct Pair {
        float l, r;
    } scratch_[max_block_frames];
    std::atomic<Word> clips_[2]{}, faults_{};
    enum Transition : Byte { idle, fade_out, fade_in };
    std::atomic<Transition> transition_{idle};
    int gain_{};
    unsigned active_{};
};

extern Processor processor;
extern Settings settings;
hid::Status command(const hid::Report& request, hid::Report& out, Word rate, bool live);
} // namespace mizunagi::eq
