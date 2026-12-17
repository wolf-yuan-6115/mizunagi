#pragma once

namespace mizunagi {

enum class VbusEvent { unchanged, restored, interrupted };

constexpr VbusEvent vbus_event(bool was_valid, bool valid, bool latched)
{
    if (latched || (was_valid && !valid)) {
        return VbusEvent::interrupted;
    }
    return valid != was_valid ? VbusEvent::restored : VbusEvent::unchanged;
}

} // namespace mizunagi
