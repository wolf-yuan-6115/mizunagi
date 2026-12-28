#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace mizunagi::hid {

using Byte = std::uint8_t;
using Word = std::uint32_t;
constexpr Byte revision = 1, feature = 0x10, report_bytes = 64;
constexpr Byte vu_report_id = 2, spectrum_report_id = 3;

enum Opcode : Byte {
    caps = 1,
    diagnostic,
    result,
    eq_state = 0x10,
    read_profile,
    select_profile,
    preview,
    save_profile,
    set_startup,
    subscribe = 0x20,
    ping,
    unsubscribe,
    release,
    once,
};
enum Status : Byte {
    ok,
    pending,
    invalid,
    unsupported,
    stale,
    expired,
    busy,
    unavailable,
    interrupted,
    timeout,
    failed,
    conflict,
    storage_busy
};

inline Word read(const Byte* p, unsigned width = 4)
{
    Word n = 0;
    for (unsigned i = 0; i < width; ++i)
        n |= Word{p[i]} << (8 * i);
    return n;
}
inline void write(Byte* p, Word n, unsigned width = 4)
{
    for (unsigned i = 0; i < width; ++i)
        p[i] = n >> (8 * i);
}

struct Report : std::array<Byte, report_bytes> {
    Opcode opcode() const { return static_cast<Opcode>((*this)[2]); }
    Byte page() const { return (*this)[13]; }
    Word id() const { return read(data() + 4); }
    Word session() const { return read(data() + 8); }
    const Byte* payload() const { return data() + 16; }
    Byte* payload() { return data() + 16; }
    void put(unsigned offset, Word n, unsigned width = 4)
    {
        write(payload() + offset, n, width);
        if (offset + width > payload_length())
            (*this)[12] = offset + width;
    }
    Byte payload_length() const { return (*this)[12]; }
    Report reply(Status s = ok) const;
    Status validate() const;
};

struct Work {
    Report request;
    Word ticket, received;
};

// USB owns submission. Foreground holds InterruptGuard only for take/complete.
// Keep the active slow result pinned while heartbeat traffic rotates the cache.
class Mailbox {
public:
    bool submit(std::span<const Byte> data, Word now);
    const Report& response();
    bool take(Work& work);
    void complete(Word ticket, const Report& reply, Word now);
    void reset();
    Word generation() const { return generation_; }

private:
    struct Entry {
        Work work{};
        Report reply{};
        Word updated{};
        bool unread{};
    };
    Entry entries_[10]{};
    Report response_{feature, revision};
    Word generation_{}, next_{}, current_{}, queued_{}, lookup_{};
    unsigned cursor_{};
};
} // namespace mizunagi::hid
