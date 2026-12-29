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

#include "uart.hpp"

#include "log.hpp"
#include "uart_rx.hpp"
#include "fsl_clock.h"
#include "fsl_iomuxc.h"
#include "fsl_lpuart.h"

namespace mizunagi::uart {
namespace {

ByteQueue<1024> tx;
UartRx rx;
bool ready;
constexpr auto reply_reserve = logging::Line{}.bytes.size();
constexpr auto rx_errors = LPUART_DATA_FRETSC_MASK | LPUART_DATA_PARITYE_MASK | LPUART_DATA_NOISY_MASK;

} // namespace

void initialize()
{
    CLOCK_SetMux(kCLOCK_UartMux, 1); // 24 MHz crystal.
    CLOCK_SetDiv(kCLOCK_UartDiv, 0);
    lpuart_config_t config;
    LPUART_GetDefaultConfig(&config);
    config.baudRate_Bps = 115200;
    config.enableTx = true;
    IOMUXC_SetPinConfig(IOMUXC_GPIO_09_LPUART1_RXD, IOMUXC_SW_PAD_CTL_PAD_HYS(1)); // External pull-up.
    IOMUXC_SetPinMux(IOMUXC_GPIO_09_LPUART1_RXD, 0);
    config.enableRx = true;
    if (LPUART_Init(LPUART1, &config, 24000000) != kStatus_Success) {
        return;
    }
    IOMUXC_SetPinConfig(IOMUXC_GPIO_10_LPUART1_TXD, IOMUXC_SW_PAD_CTL_PAD_DSE(3));
    IOMUXC_SetPinMux(IOMUXC_GPIO_10_LPUART1_TXD, 0);
    ready = true;
    NVIC_SetPriority(LPUART1_IRQn, 15);
    LPUART_EnableInterrupts(LPUART1, kLPUART_RxDataRegFullInterruptEnable | kLPUART_RxOverrunInterruptEnable);
    NVIC_EnableIRQ(LPUART1_IRQn);
}

bool read(char& byte) { return rx.read(byte); }

bool write(std::span<const char> line)
{
    if (!ready || !tx.write(line)) {
        return false;
    }
    LPUART_EnableInterrupts(LPUART1, kLPUART_TxDataRegEmptyInterruptEnable);
    return true;
}

void log(std::span<const char> line)
{
    // Leave room for a full command reply even during a burst of logs.
    if (tx.free() >= line.size() + reply_reserve) {
        write(line);
    }
}

bool idle()
{
    return !ready || (tx.empty() && (LPUART1->STAT & LPUART_STAT_TC_MASK));
}

extern "C" void LPUART1_IRQHandler()
{
    if (LPUART1->STAT & LPUART_STAT_OR_MASK) {
        rx.lose_data();
        // Buffered bytes predate the overrun and cannot resynchronize the input.
        LPUART1->FIFO = (LPUART1->FIFO & ~(LPUART_FIFO_RXUF_MASK | LPUART_FIFO_TXOF_MASK)) | LPUART_FIFO_RXFLUSH_MASK;
        LPUART_ClearStatusFlags(LPUART1, kLPUART_RxOverrunFlag);
    }
    for (unsigned slots = 0; slots < 8; ++slots) {
        const auto status = LPUART1->STAT;
        if ((status & (LPUART_STAT_OR_MASK | LPUART_STAT_RDRF_MASK)) != LPUART_STAT_RDRF_MASK) {
            break;
        }
        const auto data = LPUART1->DATA;
        if (data & rx_errors) {
            rx.lose_data();
        } else {
            rx.receive(static_cast<char>(data & 0xff));
        }
    }
    if (LPUART1->CTRL & LPUART_CTRL_TIE_MASK) {
        for (unsigned slots = 0; slots < 8 && (LPUART1->STAT & LPUART_STAT_TDRE_MASK); ++slots) {
            char byte;
            if (!tx.pop(byte)) {
                LPUART_DisableInterrupts(LPUART1, kLPUART_TxDataRegEmptyInterruptEnable);
                break;
            }
            LPUART_WriteByte(LPUART1, static_cast<std::uint8_t>(byte));
        }
    }
    __DSB();
}

} // namespace mizunagi::uart
