#pragma once

#include <cstdint>
#include <optional>

namespace mizunagi {

enum class VbusEvent { unchanged, restored, interrupted, ignored_dip };

constexpr VbusEvent vbus_event(bool was_valid, bool valid, bool latched)
{
    if (latched || (was_valid && !valid)) {
        return VbusEvent::interrupted;
    }
    return valid != was_valid ? VbusEvent::restored : VbusEvent::unchanged;
}

class VbusFilter {
public:
    VbusEvent sample(std::uint32_t now, bool starting, bool was_valid, bool valid, bool latched)
    {
        // On the first board, charging the ±8 V rails briefly deasserted VBUS_VALID.
        // Allow recovery only during converter startup with the amp off. A latched
        // edge always takes the immediate stop path, even if VBUS has recovered.
        constexpr std::uint32_t dip_cutoff_ms = 5;
        if (low_since_ && now - *low_since_ >= dip_cutoff_ms) {
            low_since_.reset();
            return VbusEvent::interrupted;
        }
        if (!starting || !was_valid || latched) {
            low_since_.reset();
            return vbus_event(was_valid, valid, latched);
        }
        if (valid && low_since_) {
            low_since_.reset();
            return VbusEvent::ignored_dip;
        }
        if (!valid && !low_since_) {
            low_since_ = now;
        }
        return VbusEvent::unchanged;
    }

private:
    std::optional<std::uint32_t> low_since_;
};

} // namespace mizunagi
