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
