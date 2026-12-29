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

#include "audio.hpp"
#include "usb/protocol.hpp"

namespace mizunagi::eq {
using hid::Byte;
using hid::Word;

enum Filter : Byte { peak, low_shelf, high_shelf, low_pass, high_pass, notch };

// Q, shelf slope and gains use hundredths on the wire and in the journal.
constexpr unsigned profile_count = 5, band_count = 10;
constexpr int min_hz = 20, max_hz = 20000;
constexpr int min_q = 10, max_q = 1000, max_slope = 100;
constexpr int max_band_gain = 1200, min_preamp = -3000, max_preamp = 600;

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
    std::array<Band, band_count> bands{};
    Byte manual{};
    std::int16_t gain{};
    bool valid() const;
    bool operator==(const Profile&) const = default;
};

struct Settings {
    Profile slots[profile_count]{}, working{};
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
        float a1, a2, twice_g, direct, band_mix, low_mix;
        State l, r;
    };
    struct Bank {
        Section filters[band_count];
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
