#pragma once

#include "console/console.hpp"

namespace mizunagi::hid {
void initialize(Word rate);
void service(UsbAudio& usb, Board& board, Console& console);
} // namespace mizunagi::hid
