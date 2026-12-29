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

#include "nor.hpp"
#include "board.hpp"
#include "fsl_device_registers.h"

#ifdef MIZUNAGI_ITCM
namespace mizunagi::nor {
using eq::Page;
using eq::Word;

namespace {
constexpr Word errors = FLEXSPI_INTR_IPCMDERR_MASK | FLEXSPI_INTR_IPCMDGE_MASK | FLEXSPI_INTR_SEQTIMEOUT_MASK;

bool wait(Word flag)
{
    const auto start = DWT->CYCCNT;
    for (;;) {
        Word status = FLEXSPI->INTR;
        if ((status & errors) || DWT->CYCCNT - start > 800000)
            return false;
        if (status & flag)
            return true;
    }
}

// FCB sequences 1, 3, 5 and 9 are RDSR, WREN, sector erase and page
// program. Use one 64-bit FIFO watermark, prefill before the trigger.
bool command(Word sequence, Word offset, const Page* data = nullptr)
{
    FLEXSPI->FLSHCR2[0] = FLEXSPI->FLSHCR2[0] | FLEXSPI_FLSHCR2_CLRINSTRPTR_MASK;
    FLEXSPI->INTR = errors | FLEXSPI_INTR_IPCMDDONE_MASK;
    FLEXSPI->IPCR0 = offset;
    FLEXSPI->IPRXFCR = FLEXSPI_IPRXFCR_CLRIPRXF_MASK;
    FLEXSPI->IPTXFCR = FLEXSPI_IPTXFCR_CLRIPTXF_MASK;
    FLEXSPI->IPCR1 = FLEXSPI_IPCR1_ISEQID(sequence) | (data ? 256 : sequence == 1 ? 1 : 0);
    if (data) {
        for (unsigned i = 0; i < 256; i += 8) {
            if (i >= 128 && !wait(FLEXSPI_INTR_IPTXWE_MASK))
                return false;
            FLEXSPI->TFDR[0] = hid::read(&(*data)[i]);
            FLEXSPI->TFDR[1] = hid::read(&(*data)[i + 4]);
            FLEXSPI->INTR = FLEXSPI_INTR_IPTXWE_MASK;
            if (i == 120)
                FLEXSPI->IPCMD = 1;
        }
    } else
        FLEXSPI->IPCMD = 1;
    return wait(FLEXSPI_INTR_IPCMDDONE_MASK);
}

void flush()
{
    FLEXSPI->MCR0 = FLEXSPI->MCR0 | FLEXSPI_MCR0_SWRESET_MASK;
    const auto start = DWT->CYCCNT;
    while (FLEXSPI->MCR0 & FLEXSPI_MCR0_SWRESET_MASK) {
        if (DWT->CYCCNT - start > 800000)
            Board::storage_timeout();
    }
    __DSB();
    __ISB();
}

// ROM only needs the AHB read sequence. Install and verify the four
// IP sequences independently, leaving the active XIP sequence untouched.
bool initialize_nor()
{
    struct Sequence {
        Word index, first, second;
    };
    constexpr Sequence commands[] = {
        {4, 0x24010405, 0}, {12, 0x00000406, 0}, {20, 0x08180420, 0}, {36, 0x08180402, 0x2004}};
    constexpr Word idle = FLEXSPI_STS0_ARBIDLE_MASK | FLEXSPI_STS0_SEQIDLE_MASK;
    __DSB();
    const auto start = DWT->CYCCNT;
    while ((FLEXSPI->STS0 & idle) != idle)
        if (DWT->CYCCNT - start > 800000)
            return false;
    FLEXSPI->LUTKEY = 0x5af05af0;
    FLEXSPI->LUTCR = 2;
    for (const auto& seq : commands) {
        FLEXSPI->LUT[seq.index] = seq.first;
        FLEXSPI->LUT[seq.index + 1] = seq.second;
        FLEXSPI->LUT[seq.index + 2] = 0;
        FLEXSPI->LUT[seq.index + 3] = 0;
    }
    FLEXSPI->LUTKEY = 0x5af05af0;
    FLEXSPI->LUTCR = 1;
    __DSB();
    for (const auto& seq : commands) {
        if (FLEXSPI->LUT[seq.index] != seq.first || FLEXSPI->LUT[seq.index + 1] != seq.second ||
            FLEXSPI->LUT[seq.index + 2] || FLEXSPI->LUT[seq.index + 3])
            return false;
    }
    return true;
}

bool program(unsigned page, const Page* data)
{
    if (page >= 2 * eq::pages || (!data && page % eq::pages))
        return false;
    const Word offset = settings_offset + sizeof(Page) * page;
    const auto start = Board::milliseconds();
    bool timed_out = false;
    // Block speculative XIP reads while the NOR cannot serve AHB traffic.
    __DSB();
    ARM_MPU_SetRegion(ARM_MPU_RBAR(1, 0x60000000),
                      ARM_MPU_RASR(1, ARM_MPU_AP_NONE, 0, 0, 0, 0, 0, ARM_MPU_REGION_SIZE_2MB));
    __DSB();
    __ISB();
    bool success = command(3, offset) && command(data ? 9 : 5, offset, data);
    if (!success)
        flush();
    // Never return into XIP while WIP is set, including after a lost
    // completion. A failed status transfer cannot establish readiness.
    for (;;) {
        if (!timed_out && Board::milliseconds() - start > (data ? 8u : 600u)) {
            timed_out = true;
            success = false;
            Board::storage_timeout();
        }
        if (!command(1, offset)) {
            success = false;
            flush();
        } else if (!(FLEXSPI->RFDR[0] & 1))
            break;
    }
    flush();
    ARM_MPU_ClrRegion(1);
    __DSB();
    __ISB();
    SCB_InvalidateDCache_by_Addr(reinterpret_cast<void*>(0x60000000 + offset), data ? 256 : 4096);
    return success;
}
} // namespace

eq::Journal::Write initialize_writer()
{
    return initialize_nor() ? program : nullptr;
}

} // namespace mizunagi::nor
#endif
