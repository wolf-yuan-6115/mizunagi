#include "usb_hid.hpp"

namespace mizunagi::hid {

bool Commands::accept(std::span<const std::uint8_t> report)
{
    if (report.size() != report_bytes || report[0] != command_report_id) {
        return false;
    }

    ResetTarget target;
    switch (report[1]) {
    case 0x01: // Reboot into the Mizunagi application after audio shuts down.
        target = ResetTarget::application;
        break;
    case 0x02: // Enter the RT1011 ROM downloader for USB firmware flashing.
        target = ResetTarget::rom_downloader;
        break;
    default:
        return false;
    }
    return request_reset(target);
}

bool Commands::request_reset(ResetTarget target)
{
    auto expected = ResetTarget::none;
    return pending_.compare_exchange_strong(expected, target, std::memory_order_release, std::memory_order_relaxed);
}

} // namespace mizunagi::hid
