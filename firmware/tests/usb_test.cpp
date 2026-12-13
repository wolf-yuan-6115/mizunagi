#include "suites.hpp"

#include "audio.hpp"
#include "descriptors.hpp"
#include "usb_vbus.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <span>

namespace mizunagi::tests {
namespace {

void descriptor_test()
{
    uac::Descriptors descriptors({0x1209, 1, 499});
    assert(descriptors.device[8] == 9 && descriptors.device[9] == 0x12);
    assert(descriptors.high_speed[8] == 250);
    for (const bool high_speed : {false, true}) {
        for (const bool other_speed : {false, true}) {
            const auto config = descriptors.configuration(high_speed, other_speed);
            assert(config.size() == uac::decode(config.subspan(2, 2)));
            assert(config[1] == (other_speed ? 7 : 2));
            unsigned endpoint_count = 0;
            bool exact_32_bit_slots = false;
            for (unsigned offset = 0; offset < config.size();) {
                const auto length = config[offset];
                assert(length >= 2 && offset + length <= config.size());
                const auto descriptor = config.subspan(offset, length);
                if (descriptor[1] == 5) {
                    ++endpoint_count;
                    if (descriptor[2] == uac::out_endpoint) {
                        assert(descriptor[3] == 5 && descriptor[6] == 1);
                        assert(uac::decode(descriptor.subspan(4, 2)) == 392);
                    }
                    if (descriptor[2] == uac::feedback_endpoint) {
                        assert(descriptor[3] == 0x11 && descriptor[4] == 4 && descriptor[6] == 4);
                    }
                }
                if (length == 6 && descriptor[1] == 0x24 && descriptor[2] == 2) {
                    exact_32_bit_slots = descriptor[3] == 1 && descriptor[4] == 4 && descriptor[5] == 32;
                }
                offset += length;
            }
            const bool audio = high_speed != other_speed;
            assert(endpoint_count == (audio ? 3u : 0u) && exact_32_bit_slots == audio);
        }
    }
    assert(uac::Descriptors::string(1, 0x409).size() == 18);
    assert(uac::Descriptors::string(1, 0x411).empty());

    std::array<std::uint8_t, 98> range{};
    assert(uac::clock_range(0xff, range) == 98);
    assert(uac::decode(std::span{range}.first(2)) == 8);
    for (unsigned i = 0; i < rates.size(); ++i) {
        const auto triplet = std::span{range}.subspan(2 + 12 * i, 12);
        assert(uac::decode(triplet.first(4)) == rates[i].hz);
        assert(uac::decode(triplet.subspan(4, 4)) == rates[i].hz);
        assert(uac::decode(triplet.last(4)) == 0);
    }
    assert(uac::clock_range(0x80, range) == 14);
    assert(uac::decode(std::span{range}.subspan(2, 4)) == 384000);
}

void vbus_dip_test()
{
    assert(vbus_event(true, true, false) == VbusEvent::unchanged);
    assert(vbus_event(true, true, true) == VbusEvent::interrupted);
    assert(vbus_event(true, false, false) == VbusEvent::interrupted);
    assert(vbus_event(true, false, true) == VbusEvent::interrupted);
    assert(vbus_event(false, true, false) == VbusEvent::restored);
    assert(vbus_event(false, false, false) == VbusEvent::unchanged);
}

} // namespace

void test_usb()
{
    descriptor_test();
    vbus_dip_test();
}

} // namespace mizunagi::tests
