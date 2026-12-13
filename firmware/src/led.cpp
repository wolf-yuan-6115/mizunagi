#include "led.hpp"

#include "board.hpp"
#include "fsl_dmamux.h"
#include "fsl_edma.h"
#include "fsl_pit.h"

#include <array>

namespace mizunagi {
namespace {

constexpr unsigned led_channel = 0; // PIT 0 routes to a periodically triggered DMAMUX channel.
constexpr std::uint32_t rgb_pin = 1u << 15;
alignas(32) __attribute__((section(".dma"))) std::array<std::uint32_t, led_words> waveform;

} // namespace

void LedStrip::initialize()
{
    CLOCK_SetMux(kCLOCK_PerclkMux, 1); // 24 MHz crystal
    CLOCK_SetDiv(kCLOCK_PerclkDiv, 0);
    pit_config_t config{};
    PIT_GetDefaultConfig(&config);
    PIT_Init(PIT, &config);
    PIT_SetTimerPeriod(PIT, kPIT_Chnl_0, 6); // 250 ns × 5 = 1.25 µs per symbol.
    DMAMUX_EnablePeriodTrigger(DMAMUX, led_channel);
    DMAMUX_EnableAlwaysOn(DMAMUX, led_channel, true);
    start(0);
    while (frames_.sending()) {
        service(0);
    }
}

void LedStrip::start(std::uint8_t lit)
{
    encode_led_frame(waveform, lit, rgb_pin);
    EDMA_ResetChannel(DMA0, led_channel);
    edma_transfer_config_t transfer{};
    EDMA_PrepareTransfer(&transfer, waveform.data(), 4, const_cast<std::uint32_t*>(&GPIO1->DR_TOGGLE),
                         4, 4, sizeof(waveform), kEDMA_MemoryToPeripheral);
    EDMA_SetTransferConfig(DMA0, led_channel, &transfer, nullptr);
    GPIO1->DR_SET = rgb_pin;
    PIT_ClearStatusFlags(PIT, kPIT_Chnl_0, kPIT_TimerFlag);
    __DSB();
    DMAMUX_EnableChannel(DMAMUX, led_channel);
    EDMA_EnableChannelRequest(DMA0, led_channel);
    frames_.start(Board::milliseconds(), lit);
    PIT_StartTimer(PIT, kPIT_Chnl_0);
}

void LedStrip::stop()
{
    PIT_StopTimer(PIT, kPIT_Chnl_0);
    DMAMUX_DisableChannel(DMAMUX, led_channel);
    EDMA_DisableChannelRequest(DMA0, led_channel);
    GPIO1->DR_SET = rgb_pin;
    EDMA_ClearChannelStatusFlags(DMA0, led_channel, kEDMA_ErrorFlag | kEDMA_DoneFlag | kEDMA_InterruptFlag);
    __DSB();
}

void LedStrip::service(std::uint8_t lit)
{
    const auto now = Board::milliseconds();
    if (frames_.sending()) {
        const auto status = EDMA_GetChannelStatusFlags(DMA0, led_channel);
        const bool failed = (status & kEDMA_ErrorFlag) != 0;
        const bool done = (status & kEDMA_DoneFlag) != 0 && !failed;
        if (done || failed || frames_.timed_out(now)) {
            stop();
            frames_.finish(Board::milliseconds(), done);
            if (!done) {
                counters.led_errors = counters.led_errors + 1;
            }
        }
    } else if (frames_.ready(now, lit)) {
        start(lit);
    }
}

} // namespace mizunagi
