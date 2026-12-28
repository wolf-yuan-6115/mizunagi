#pragma once

#include "equalizer.hpp"

namespace mizunagi::eq {
constexpr unsigned pages = 16;
using Page = std::array<Byte, 256>;
using Region = std::span<const Page, 2 * pages>;

class Journal {
public:
    using Write = bool (*)(unsigned page, const Page* data); // null erases one sector
    void load(Region region, Settings& settings);
    bool recovered() const { return recovered_; }
    bool blank() const { return blank_; }
    bool maintenance_needed() const { return migrating_ || free_[active_] <= 2; }
    bool full() const { return free_[active_] == 0 || migrating_; }
    hid::Status save(Region region, Write write, Settings& settings, Byte startup);
    // At most one verified page copy or one erase per idle call.
    hid::Status maintain(Region region, Write write);

private:
    void scan(Region region);
    bool append(Region region, Write write, Page& data);
    int latest_[profile_count + 1]{};
    Word serial_{};
    unsigned free_[2]{}, active_{};
    bool recovered_{}, blank_{}, migrating_{};
};
} // namespace mizunagi::eq
