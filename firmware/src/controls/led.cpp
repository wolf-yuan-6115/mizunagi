/*
 * Mizunagi firmware and web app for the USB-C headphone DAC
 * Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "led.hpp"

#include "board/board.hpp"
#include "fsl_dmamux.h"
#include "fsl_edma.h"
#include "fsl_pit.h"

#include <array>

namespace mizunagi {
namespace {

constexpr unsigned led_channel = 0; // PIT 0 routes to a periodically triggered DMAMUX channel.
constexpr std::uint32_t rgb_pin = 1u << 15;
alignas(32) __attribute__((section(".dma"))) std::array<std::uint32_t, led_words> waveform;
bool dma_failed; // Published by the error ISR and consumed with interrupts masked.

} // namespace

void LedStrip::initialize()
{
    CLOCK_SetMux(kCLOCK_PerclkMux, 1); // 24 MHz crystal
    CLOCK_SetDiv(kCLOCK_PerclkDiv, 0);
    pit_config_t config{};
    PIT_GetDefaultConfig(&config);
    PIT_Init(PIT, &config);
    DMAMUX_EnablePeriodTrigger(DMAMUX, led_channel);
    DMAMUX_EnableAlwaysOn(DMAMUX, led_channel, true);
    start({}, LedTiming::normal);
    while (frames_.sending()) {
        service({}, LedTiming::normal, false);
    }
}

void LedStrip::start(const LedFrame& frame, LedTiming timing)
{
    encode_led_frame(waveform, frame, rgb_pin);
    InterruptGuard guard;
    // Check after encoding so an intervening interrupt cannot invalidate the window.
    if (!frames_.try_start(Board::milliseconds(), frame, timing, Board::audio_dma_near_reload())) {
        return;
    }
    EDMA_ResetChannel(DMA0, led_channel);
    edma_transfer_config_t transfer{};
    EDMA_PrepareTransfer(&transfer, waveform.data(), 4, const_cast<std::uint32_t*>(&GPIO1->DR_TOGGLE),
                         4, 4, sizeof(waveform), kEDMA_MemoryToPeripheral);
    EDMA_SetTransferConfig(DMA0, led_channel, &transfer, nullptr);
    GPIO1->DR_SET = rgb_pin;
    // Change the period only while the timer is stopped between frames.
    PIT_SetTimerPeriod(PIT, kPIT_Chnl_0, static_cast<unsigned>(timing));
    PIT_ClearStatusFlags(PIT, kPIT_Chnl_0, kPIT_TimerFlag);
    __DSB();
    EDMA_EnableChannelInterrupts(DMA0, led_channel, kEDMA_ErrorInterruptEnable);
    DMAMUX_EnableChannel(DMAMUX, led_channel);
    EDMA_EnableChannelRequest(DMA0, led_channel);
    PIT_StartTimer(PIT, kPIT_Chnl_0);
}

void LedStrip::stop()
{
    PIT_StopTimer(PIT, kPIT_Chnl_0);
    DMAMUX_DisableChannel(DMAMUX, led_channel);
    EDMA_DisableChannelRequest(DMA0, led_channel);
    EDMA_DisableChannelInterrupts(DMA0, led_channel, kEDMA_ErrorInterruptEnable);
    GPIO1->DR_SET = rgb_pin;
    EDMA_ClearChannelStatusFlags(DMA0, led_channel, kEDMA_ErrorFlag | kEDMA_DoneFlag | kEDMA_InterruptFlag);
    __DSB();
}

void LedStrip::handle_dma_error()
{
    if (DMA0->ERR & (1u << led_channel)) {
        stop();
        dma_failed = true;
    }
}

void LedStrip::service(const LedFrame& frame, LedTiming timing, bool blackout)
{
    blackout_requested_ |= blackout;
    if (!frames_.sending()) {
        if (frames_.showing_black()) {
            blackout_requested_ = false;
        }
        const LedFrame black{};
        const auto& next = blackout_requested_ ? black : frame;
        if (frames_.ready(Board::milliseconds(), next, blackout_requested_)) {
            start(next, blackout_requested_ ? LedTiming::normal : timing);
        }
        return;
    }

    bool done;
    {
        InterruptGuard guard;
        const auto status = EDMA_GetChannelStatusFlags(DMA0, led_channel);
        const bool failed = dma_failed || (status & kEDMA_ErrorFlag) != 0;
        done = (status & kEDMA_DoneFlag) != 0 && !failed;
        if (!done && !failed && !frames_.timed_out(Board::milliseconds())) {
            return;
        }
        stop();
        dma_failed = false;
    }
    frames_.finish(Board::milliseconds(), done);
    if (!done) {
        counters.led_errors = counters.led_errors + 1;
    }
}

} // namespace mizunagi
