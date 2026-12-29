# Mizunagi firmware and web app for the USB-C headphone DAC
# Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU Affero General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU Affero General Public License for more details.
#
# You should have received a copy of the GNU Affero General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

"""Verify the binary layout that the RT1010 ROM sees."""

from pathlib import Path
from struct import unpack_from
import sys


IMAGE_LIMIT = 0x1FE000  # Last two 4 KiB sectors hold settings.
FCB_OFFSET = 0x400
FCB_SIZE = 0x200
FCB_PAD_COUNT = 0x45
FCB_READ_LUT = 0x80
READ_LUT_BY_PADS = {
    1: (0x08180403, 0x00002404, 0, 0),  # Single-pad 0x03 read.
    4: (0x0818046B, 0x26043208, 0, 0),  # Quad output 0x6B read with eight dummy clocks.
}


def check(image: bytes) -> None:
    base = 0x60000000
    flash_size = 2 * 1024 * 1024
    if not 0x2400 < len(image) <= IMAGE_LIMIT:
        raise ValueError("Image length is outside the XIP flash bounds")
    fcb = image[FCB_OFFSET:FCB_OFFSET + FCB_SIZE]
    if unpack_from("<I", fcb)[0] != 0x42464346:
        raise ValueError("Missing FlexSPI configuration block at 0x400")
    if unpack_from("<4I", fcb, FCB_READ_LUT) != READ_LUT_BY_PADS.get(fcb[FCB_PAD_COUNT]):
        raise ValueError("Invalid GD25Q16C flash read sequence")
    if fcb[0x10] or fcb[0x1C]:  # Device mode and configuration command enables.
        raise ValueError("The boot FCB must leave both flash status registers intact")
    header, entry, _, dcd, boot_data, self_address, csf, _ = unpack_from("<8I", image, 0x1000)
    if (header, entry, dcd, self_address, csf) != (0x412000D1, base + 0x2000, 0, base + 0x1000, 0):
        raise ValueError("Invalid RT1010 IVT at 0x1000")
    if boot_data != base + 0x1020 or unpack_from("<3I", image, boot_data - base) != (base, flash_size, 0):
        raise ValueError("Invalid Boot Data")
    stack, reset = unpack_from("<2I", image, entry - base)
    if stack != 0x20008000 or reset & 1 == 0 or not base + 0x2400 <= reset < base + len(image):
        raise ValueError("Invalid Cortex-M reset vectors")


if __name__ == "__main__":
    try:
        check(Path(sys.argv[1]).read_bytes())
    except ValueError as error:
        raise SystemExit(str(error)) from error
