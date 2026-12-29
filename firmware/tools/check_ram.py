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

"""Reject direct XIP dependencies from code that runs during NOR writes."""

import subprocess
import sys


def verify(readelf, elf):
    output = subprocess.check_output([readelf, "-rW", elf], text=True)
    section = ""
    checked = 0
    for line in output.splitlines():
        if line.startswith("Relocation section"):
            section = line.split("'")[1]
        fields = line.split()
        if section not in (".rel.itcm", ".rel.data") or len(fields) < 5 or not fields[2].startswith("R_ARM"):
            continue
        if section == ".rel.itcm":
            checked += 1
        if 0x60000000 <= int(fields[3], 16) < 0x60200000:
            raise SystemExit(f"Flash-busy path references XIP from {section}: {line}")
    if not checked:
        raise SystemExit("Missing ITCM relocation records")


if __name__ == "__main__":
    verify(*sys.argv[1:])
