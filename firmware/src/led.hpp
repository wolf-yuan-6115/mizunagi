#pragma once

#include "controls.hpp"

namespace mizunagi {

class LedStrip {
public:
    void initialize();
    void service(const LedFrame& frame, bool blackout);
    static void handle_dma_error();

private:
    void start(const LedFrame& frame);
    static void stop();

    LedFrames frames_;
    bool blackout_requested_{};
};

} // namespace mizunagi
