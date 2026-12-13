#pragma once

#include "controls.hpp"

namespace mizunagi {

class LedStrip {
public:
    void initialize();
    void service(std::uint8_t lit);
    static void handle_dma_error();

private:
    void start(std::uint8_t lit);
    static void stop();

    LedFrames frames_;
};

} // namespace mizunagi
