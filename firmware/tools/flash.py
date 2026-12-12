"""Program and verify a Mizunagi XIP image from the RT1010 ROM loader."""

import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from time import monotonic, sleep

from check_image import check


ROM = ["sdphost", "--usb", "0x1fc9:0x0145"]
LOADER = ["blhost", "--usb", "0x15a2:0x0073"]
LOAD_ADDRESS = "0x20205800"
FCB_ADDRESS = "0x2000"
XIP_BASE = "0x60000000"
SECTOR_BYTES = 4096


def command(tool: list[str], *args: str | Path) -> None:
    subprocess.run([*tool, *args], check=True, timeout=60)


def wait_for_flashloader() -> None:
    deadline = monotonic() + 10
    while monotonic() < deadline:
        try:
            probe = subprocess.run(
                [*LOADER, "get-property", "1"],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=2, check=False,
            )
            if probe.returncode == 0:
                return
        except subprocess.TimeoutExpired:
            pass
        sleep(0.25)
    raise RuntimeError("The RT1010 RAM flashloader did not answer over USB")


def program(loader_path: Path, image_path: Path) -> None:
    image = image_path.read_bytes()
    check(image)
    with loader_path.open("rb") as loader_file:
        if loader_file.read(3) != bytes((0xd1, 0, 0x20)):
            raise ValueError("Expected an RT1010 IVT flashloader image")

    erase_size = (len(image) + SECTOR_BYTES - 1) // SECTOR_BYTES * SECTOR_BYTES
    padded = image.ljust(erase_size, b"\xff")
    with TemporaryDirectory(prefix="mizunagi-flash-") as directory:
        staging = Path(directory)
        fcb = staging / "fcb.bin"
        payload = staging / "image.bin"
        readback = staging / "readback.bin"
        fcb.write_bytes(image[0x400:0x600])
        payload.write_bytes(padded)

        command(ROM, "write-file", LOAD_ADDRESS, loader_path)
        command(ROM, "jump-address", LOAD_ADDRESS)
        wait_for_flashloader()
        command(LOADER, "write-memory", FCB_ADDRESS, fcb)
        command(LOADER, "configure-memory", "9", FCB_ADDRESS)
        command(LOADER, "flash-erase-region", XIP_BASE, hex(erase_size))
        command(LOADER, "write-memory", XIP_BASE, payload)
        command(LOADER, "read-memory", XIP_BASE, hex(erase_size), readback)
        if readback.read_bytes() != padded:
            raise RuntimeError("Flash readback differs from the image")
    print(f"Verified {erase_size} bytes at {XIP_BASE}. Reset in normal boot mode.")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("flashloader", type=Path, help="NXP RT1010 ivt_flashloader.bin")
    parser.add_argument("image", type=Path, help="Mizunagi XIP binary")
    args = parser.parse_args()
    try:
        program(args.flashloader.resolve(), args.image.resolve())
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
