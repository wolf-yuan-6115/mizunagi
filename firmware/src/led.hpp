#pragma once

#include <cstdint>

namespace mizunagi {

class LedStrip {
public:
    void initialize();
    void service(std::uint32_t now, std::uint8_t lit);

private:
    void start(std::uint32_t now, std::uint8_t lit);
    void stop();

    std::uint32_t deadline_{};
    std::uint32_t latch_until_{};
    std::uint32_t next_update_{};
    std::uint8_t shown_{0xff};
    bool sending_{};
};

} // namespace mizunagi
