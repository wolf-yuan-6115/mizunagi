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
#include "clock_config.h"
#include "fsl_dmamux.h"
#include "fsl_edma.h"
#include "fsl_iomuxc.h"

#include <cstddef>

namespace mizunagi {
namespace {

constexpr unsigned led_channel = 0;
constexpr std::uint32_t rgb_pin = 1u << 15;
static_assert(BOARD_BOOTCLOCKRUN_400M_LPSPI_CLK_ROOT == 105600000);
static_assert(led_spi_command(1, 23) == (LPSPI_TCR_PCS(1) | LPSPI_TCR_RXMSK_MASK | LPSPI_TCR_FRAMESZ(22)));
static_assert(sizeof(LedSpiTransfer) == 8 && offsetof(LPSPI_Type, TCR) % 8 == 0 &&
              offsetof(LPSPI_Type, TDR) == offsetof(LPSPI_Type, TCR) + 4);
alignas(32) __attribute__((section(".dma"))) LedWaveform waveform;
bool dma_failed; // Published by the error ISR and consumed with interrupts masked.

} // namespace

void LedStrip::initialize()
{
    CLOCK_EnableClock(kCLOCK_Lpspi2);
    DMAMUX_SetSource(DMAMUX, led_channel, kDmaRequestMuxLPSPI2Tx);
    start({}, LedTiming::normal);
    while (frames_.sending()) {
        service({}, LedTiming::normal, false);
    }
}

void LedStrip::start(const LedFrame& frame, LedTiming timing)
{
    encode_led_frame(waveform, frame);
    InterruptGuard guard;
    // Keep the pin at GPIO idle until the SPI master owns a clean, empty FIFO.
    LPSPI2->CR = LPSPI_CR_RST_MASK;
    LPSPI2->CR = LPSPI_CR_RST_MASK | LPSPI_CR_RRF_MASK | LPSPI_CR_RTF_MASK;
    LPSPI2->CR = 0;
    LPSPI2->CFGR1 = LPSPI_CFGR1_MASTER_MASK;
    LPSPI2->CCR = LPSPI_CCR_SCKDIV(led_sck_divider - 2) | LPSPI_CCR_PCSSCK(led_pcs_setup - 1) |
                  LPSPI_CCR_SCKPCS(led_pcs_hold - 1) | LPSPI_CCR_DBT(led_spi_gap(timing) - 2);
    LPSPI2->FCR = LPSPI_FCR_TXWATER(8);
    LPSPI2->CR = LPSPI_CR_MEN_MASK;

    // Each FIFO request writes a command and a dummy data word. Wrap the
    // destination from TDR back to TCR without touching adjacent registers.
    EDMA_ResetChannel(DMA0, led_channel);
    edma_transfer_config_t transfer{};
    EDMA_PrepareTransfer(&transfer, waveform.data(), 4, const_cast<std::uint32_t*>(&LPSPI2->TCR),
                         4, sizeof(LedSpiTransfer), sizeof(waveform), kEDMA_MemoryToPeripheral);
    transfer.destOffset = 4;
    EDMA_SetTransferConfig(DMA0, led_channel, &transfer, nullptr);
    EDMA_SetModulo(DMA0, led_channel, kEDMA_ModuloDisable, kEDMA_Modulo8bytes);
    IOMUXC_SetPinMux(IOMUXC_GPIO_AD_01_LPSPI2_PCS1, 0);
    __DSB();
    frames_.start(Board::milliseconds(), frame, timing);
    EDMA_EnableChannelInterrupts(DMA0, led_channel, kEDMA_ErrorInterruptEnable);
    DMAMUX_EnableChannel(DMAMUX, led_channel);
    EDMA_EnableChannelRequest(DMA0, led_channel);
    LPSPI2->DER = LPSPI_DER_TDDE_MASK;
}

void LedStrip::stop()
{
    LPSPI2->DER = 0;
    DMAMUX_DisableChannel(DMAMUX, led_channel);
    EDMA_DisableChannelRequest(DMA0, led_channel);
    EDMA_DisableChannelInterrupts(DMA0, led_channel, kEDMA_ErrorInterruptEnable);
    GPIO1->DR_SET = rgb_pin;
    IOMUXC_SetPinMux(IOMUXC_GPIO_AD_01_GPIOMUX_IO15, 0);
    LPSPI2->CR = 0;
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
        const auto spi = LPSPI2->SR;
        const bool failed = dma_failed || (status & kEDMA_ErrorFlag) || (spi & (LPSPI_SR_TEF_MASK | LPSPI_SR_REF_MASK));
        // DMA completion only means the last pair entered the FIFO.
        done = !failed && (status & kEDMA_DoneFlag) && (spi & LPSPI_SR_TCF_MASK) &&
               !(spi & LPSPI_SR_MBF_MASK) && !(LPSPI2->FSR & LPSPI_FSR_TXCOUNT_MASK);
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
