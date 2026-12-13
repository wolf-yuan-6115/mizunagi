#pragma once

#include "controls.hpp"

namespace mizunagi {

class LedStrip {
public:
    void initialize();
    void service(std::uint8_t lit);

private:
    void start(std::uint8_t lit);
    void stop();

    LedFrames frames_;
};

} // namespace mizunagi
