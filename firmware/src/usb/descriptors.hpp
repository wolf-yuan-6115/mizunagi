#pragma once

#include "audio/audio.hpp"
#include "usb_hid.hpp"
#if MIZUNAGI_USB_CDC
#include "cdc_acm.hpp"
#endif

namespace mizunagi::uac {

inline constexpr std::uint8_t ac_interface = 0;
inline constexpr std::uint8_t as_interface = 1;
inline constexpr std::uint8_t clock_id = 0x10;
inline constexpr std::uint8_t feature_id = 0x02;
inline constexpr std::uint8_t out_endpoint = 0x01;
inline constexpr std::uint8_t feedback_endpoint = 0x82;
inline constexpr std::uint8_t status_endpoint = 0x83;
inline constexpr unsigned status_bytes = 6;
#if MIZUNAGI_USB_CDC
inline constexpr unsigned cdc_descriptor_bytes = cdc::descriptor_bytes;
#else
inline constexpr unsigned cdc_descriptor_bytes = 0;
#endif
inline constexpr unsigned high_speed_bytes = 159 + cdc_descriptor_bytes + hid::descriptor_bytes;
inline constexpr unsigned full_speed_bytes = 18 + cdc_descriptor_bytes + hid::descriptor_bytes;

struct Identity {
    std::uint16_t vid;
    std::uint16_t pid;
    unsigned max_power_ma;
};

struct Descriptors {
    explicit Descriptors(Identity identity);

    std::array<std::uint8_t, 18> device;
    std::array<std::uint8_t, 10> qualifier;
    std::array<std::uint8_t, high_speed_bytes> high_speed;
    std::array<std::uint8_t, full_speed_bytes> full_speed;
    std::array<std::uint8_t, high_speed_bytes> other_high_speed;
    std::array<std::uint8_t, full_speed_bytes> other_full_speed;

    std::span<const std::uint8_t> configuration(bool high, bool other_speed) const;
    static std::span<const std::uint8_t> string(unsigned index, unsigned language);
};

std::size_t clock_range(std::uint8_t rate_mask, std::span<std::uint8_t, 98> buffer);
constexpr bool rate_enabled(const Rate& rate, std::uint8_t mask)
{
    const auto match = find_rate(rate.hz);
    return match && ((mask >> (match - rates.data())) & 1) != 0;
}
void encode(std::span<std::uint8_t> data, std::uint32_t value);
std::uint32_t decode(std::span<const std::uint8_t> data);

} // namespace mizunagi::uac
