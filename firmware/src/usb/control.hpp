#pragma once

#include "console/console.hpp"

namespace mizunagi::hid {
void service(UsbAudio& usb, Board& board, Console& console, Word now);
}
