"""Report flash image size and link-time RAM allocation."""

from pathlib import Path
from subprocess import check_output
import sys


def report(nm: str, elf: Path, image: Path) -> None:
    symbols = {}
    for line in check_output([nm, "-P", "--defined-only", elf], text=True).splitlines():
        if line.startswith("__memory_"):
            name, _, value, *_ = line.split()
            symbols[name] = int(value, 16)

    try:
        flash_capacity = symbols["__memory_flash_capacity"]
        itcm_capacity = symbols["__memory_itcm_capacity"]
        itcm_used = symbols["__memory_itcm_used"]
        dtcm_capacity = symbols["__memory_dtcm_capacity"]
        dtcm_used = symbols["__memory_dtcm_used"]
        ocram_capacity = symbols["__memory_ocram_capacity"]
        ocram_used = symbols["__memory_ocram_used"]
    except KeyError as error:
        raise SystemExit(f"Missing linker symbol {error.args[0]} in {elf}") from error

    regions = (
        ("Flash", image.stat().st_size, flash_capacity),
        ("ITCM", itcm_used, itcm_capacity),
        ("DTCM", dtcm_used, dtcm_capacity),
        ("OCRAM", ocram_used, ocram_capacity),
        ("Total RAM", itcm_used + dtcm_used + ocram_used, itcm_capacity + dtcm_capacity + ocram_capacity),
    )
    print("Firmware memory usage (bytes)")
    print(f"{'Region':<12} {'Used':>10} {'Capacity':>10} {'Used %':>8}")
    for region, used, capacity in regions:
        print(f"{region:<12} {used:>10,} {capacity:>10,} {used / capacity:>8.2%}")


if __name__ == "__main__":
    nm, elf, image = sys.argv[1:]
    report(nm, Path(elf), Path(image))
