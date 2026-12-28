#pragma once

#include "protocol.hpp"

namespace mizunagi::hid {

class Streams {
public:
    static constexpr Word heartbeat_ms = 500, ttl = 3 * heartbeat_ms;
    Status command(const Report& request, Report& response, Word now, bool high_speed, bool pcm);
    void expire(Word now);
    void reset();
    void discontinuity();
    Byte demand() const;
    Byte sources() const { return (source(0) | source(1) << 1) & demand(); }
    Byte source(unsigned i) const { return stream_[i].source; }
    Word epoch(unsigned i) const { return stream_[i].epoch; }
    Word drops() const { return dropped_; }
    Word owner() const { return owner_; }
    bool capture(unsigned i) const;
    bool subscribed(unsigned i) const { return stream_[i].subscribed; }
    void publish(unsigned i, Word now, Byte flags, std::span<const Byte> levels);
    const Report* next();
    void delivered();
    bool sending() const { return sending_ < 2; }
    void retry() { sending_ = 2; }

private:
    struct Stream {
        bool subscribed{}, once{}, queued{};
        Byte source{}, part{};
        Word renewed{}, requested{}, target{}, sequence{}, epoch{};
        Report packets[2]{};
    } stream_[2];
    void invalidate(unsigned i);
    Word owner_{}, issued_{}, dropped_{};
    unsigned sending_{2}, preferred_{};
};
} // namespace mizunagi::hid
