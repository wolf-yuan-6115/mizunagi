#pragma once

#include "common/byte_queue.hpp"

namespace mizunagi {

class UartRx {
public:
    void lose_data() { discarding_ = true; }

    void receive(char byte)
    {
        if (!discarding_) {
            discarding_ = !bytes_.write({&byte, 1});
        } else if (byte == '\r' || byte == '\n') {
            // Invalidate any queued prefix and end it at a known delimiter.
            constexpr std::array invalid_line{'\0', '\n'};
            discarding_ = !bytes_.write(invalid_line);
        }
    }

    bool read(char& byte) { return bytes_.pop(byte); }

private:
    ByteQueue<256> bytes_;
    bool discarding_{};
};

} // namespace mizunagi
