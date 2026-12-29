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

#include "evkmimxrt1010_flexspi_nor_config.h"

__attribute__((section(".boot_hdr.conf"), used))
const flexspi_nor_config_t qspiflash_config = {
    .memConfig = {
        .tag = FLEXSPI_CFG_BLK_TAG,
        .version = FLEXSPI_CFG_BLK_VERSION,
        .readSampleClkSrc = kFlexSPIReadSampleClk_LoopbackInternally,
        .csHoldTime = 3,
        .csSetupTime = 3,
        .deviceType = kFlexSpiDeviceType_SerialNOR,
#if MIZUNAGI_FLASH_QUAD
        .sflashPadType = kSerialFlash_4Pads,
#else
        .sflashPadType = kSerialFlash_1Pad,
#endif
        .serialClkFreq = kFlexSpiSerialClk_30MHz,
        .sflashA1Size = 2 * 1024 * 1024,
        .lookupTable = {
#if MIZUNAGI_FLASH_QUAD
            // The ROM USB flashing recipe provisions the nonvolatile QE bit.
            [0] = FLEXSPI_LUT_SEQ(CMD_SDR, FLEXSPI_1PAD, 0x6B, RADDR_SDR, FLEXSPI_1PAD, 24),
            [1] = FLEXSPI_LUT_SEQ(DUMMY_SDR, FLEXSPI_4PAD, 8, READ_SDR, FLEXSPI_4PAD, 4),
#else
            [0] = FLEXSPI_LUT_SEQ(CMD_SDR, FLEXSPI_1PAD, 0x03, RADDR_SDR, FLEXSPI_1PAD, 24),
            [1] = FLEXSPI_LUT_SEQ(READ_SDR, FLEXSPI_1PAD, 4, STOP, FLEXSPI_1PAD, 0),
#endif
            [4] = FLEXSPI_LUT_SEQ(CMD_SDR, FLEXSPI_1PAD, 0x05, READ_SDR, FLEXSPI_1PAD, 1),
            [12] = FLEXSPI_LUT_SEQ(CMD_SDR, FLEXSPI_1PAD, 0x06, STOP, FLEXSPI_1PAD, 0),
            [20] = FLEXSPI_LUT_SEQ(CMD_SDR, FLEXSPI_1PAD, 0x20, RADDR_SDR, FLEXSPI_1PAD, 24),
            [32] = FLEXSPI_LUT_SEQ(CMD_SDR, FLEXSPI_1PAD, 0xD8, RADDR_SDR, FLEXSPI_1PAD, 24),
            [36] = FLEXSPI_LUT_SEQ(CMD_SDR, FLEXSPI_1PAD, 0x02, RADDR_SDR, FLEXSPI_1PAD, 24),
            [37] = FLEXSPI_LUT_SEQ(WRITE_SDR, FLEXSPI_1PAD, 4, STOP, FLEXSPI_1PAD, 0),
        },
    },
    .pageSize = 256,
    .sectorSize = 4096,
    .ipcmdSerialClkFreq = kFlexSpiSerialClk_30MHz,
    .isUniformBlockSize = true,
    .blockSize = 64 * 1024,
};
