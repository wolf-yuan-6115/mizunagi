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
            const bool audio = high_speed != other_speed;
            assert(config[4] == (audio ? 2 : 1) + 2 * MIZUNAGI_USB_CDC);
            unsigned endpoint_count = 0;
            bool exact_32_bit_slots = false;
#if MIZUNAGI_USB_CDC
            unsigned cdc_endpoints = 0;
            bool cdc_iad = false;
            bool cdc_union = false;
#endif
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
#if MIZUNAGI_USB_CDC
                    if (descriptor[2] == cdc::out_endpoint || descriptor[2] == cdc::in_endpoint) {
                        assert(descriptor[3] == 2);
                        assert(uac::decode(descriptor.subspan(4, 2)) == cdc::bulk_packet(audio));
                        ++cdc_endpoints;
                    }
                    if (descriptor[2] == cdc::notification_endpoint) {
                        assert(descriptor[3] == 3 && descriptor[4] == cdc::notification_packet);
                        assert(descriptor[6] == cdc::notification_interval(audio));
                        ++cdc_endpoints;
                    }
#endif
                }
                if (length == 6 && descriptor[1] == 0x24 && descriptor[2] == 2) {
                    exact_32_bit_slots = descriptor[3] == 1 && descriptor[4] == 4 && descriptor[5] == 32;
                }
#if MIZUNAGI_USB_CDC
                if (descriptor[1] == 11 && descriptor[2] == cdc::control_interface(audio)) {
                    cdc_iad = descriptor[3] == 2 && descriptor[4] == 2 && descriptor[5] == 2;
                }
                if (length == 5 && descriptor[1] == 0x24 && descriptor[2] == 6) {
                    cdc_union = descriptor[3] == cdc::control_interface(audio) &&
                                descriptor[4] == cdc::data_interface(audio);
                }
#endif
                offset += length;
            }
            assert(endpoint_count == (audio ? 3u : 0u) + 3 * MIZUNAGI_USB_CDC && exact_32_bit_slots == audio);
#if MIZUNAGI_USB_CDC
            assert(cdc_endpoints == 3 && cdc_iad && cdc_union);
#endif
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

#if MIZUNAGI_USB_CDC
void cdc_request_test()
{
    using cdc::Request;
    for (const bool high_speed : {false, true}) {
        const auto ctrl = cdc::control_interface(high_speed);
        assert(cdc::request(high_speed, 0x21, 0x20, 0, ctrl, 7) == Request::set_line_coding);
        assert(cdc::request(high_speed, 0xa1, 0x21, 0, ctrl, 7) == Request::get_line_coding);
        assert(cdc::request(high_speed, 0x21, 0x22, 3, ctrl, 0) == Request::set_control_line_state);
        assert(cdc::request(high_speed, 0x21, 0x22, 4, ctrl, 0) == Request::invalid);
        assert(cdc::request(high_speed, 0x21, 0x22, 1, ctrl, 7) == Request::invalid);
        assert(cdc::request(high_speed, 0x21, 0x20, 0, cdc::data_interface(high_speed), 7) == Request::invalid);
        assert(cdc::request(high_speed, 0xa1, 0x21, 0, 0, 7) == Request::invalid);
        assert(cdc::request(high_speed, 0x21, 0x20, 0, ctrl, 6) == Request::invalid);
        assert(cdc::request(high_speed, 0xa1, 0x20, 0, ctrl, 7) == Request::invalid);
    }
    cdc::Control control;
    assert(uac::decode(std::span{control.line_coding}.first(4)) == 115200 && !control.dtr);
    const std::array<std::uint8_t, 7> requested{0x80, 0x25, 0, 0, 0, 2, 7};
    assert(control.set_line_coding(requested) && control.line_coding == requested && !control.dtr);
    assert(!control.set_line_coding(std::span{requested}.first(6)) && control.line_coding == requested);
}
#endif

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
#if MIZUNAGI_USB_CDC
    cdc_request_test();
#endif
    vbus_dip_test();
}

} // namespace mizunagi::tests
