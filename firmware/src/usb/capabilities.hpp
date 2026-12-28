#pragma once

#include "descriptors.hpp"

namespace mizunagi::hid {

// The host uses the built mask for discovery, and the available mask to
// distinguish temporary conditions such as closed playback or a pending save.
struct Capabilities {
    uac::Identity identity;
    Byte rate_mask;
    bool amp_enabled;
    bool qualified;
    bool supports_writes;

    struct Availability {
        bool high_speed;
        bool pcm_ready;
        bool can_save;
    };
    void encode(Report& out, Availability state) const;
};

} // namespace mizunagi::hid
