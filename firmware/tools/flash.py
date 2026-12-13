"""Program and verify a Mizunagi XIP image from the RT1010 ROM loader."""

import argparse
from pathlib import Path
from struct import pack_into
import subprocess
from tempfile import TemporaryDirectory
from time import monotonic, sleep

from check_image import FCB_OFFSET, FCB_PAD_COUNT, FCB_READ_LUT, FCB_SIZE, check


ROM = ["sdphost", "--usb", "0x1fc9:0x0145"]
LOADER = ["blhost", "--usb", "0x15a2:0x0073"]
LOAD_ADDRESS = "0x20205800"
FCB_ADDRESS = "0x2000"
XIP_BASE = "0x60000000"
SECTOR_BYTES = 4096
GD25Q16C_ID = bytes.fromhex("c8 40 15")
QUAD_ENABLE = 0x02
STATUS1_WRITABLE = 0xFC  # SRP0 and block protection.
STATUS2_WRITABLE = 0x47  # CMP, LB, QE, and SRP1.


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


def configure_flash(path: Path, config: bytes | bytearray) -> None:
    path.write_bytes(config)
    command(LOADER, "write-memory", FCB_ADDRESS, path)
    command(LOADER, "configure-memory", "9", FCB_ADDRESS)


def read_flash_register(config_path: Path, config: bytes, opcode: int) -> bytes:
    # The flashloader runs LUT sequence 0 for read-memory. Use a register read there temporarily.
    register_config = bytearray(config)
    # CMD_SDR opcode, then READ_SDR of four bytes, both on one pad.
    pack_into("<4I", register_config, FCB_READ_LUT, 0x24040400 | opcode, 0, 0, 0)
    configure_flash(config_path, register_config)
    result = config_path.with_name("flash-register.bin")
    command(LOADER, "read-memory", XIP_BASE, "4", result)
    data = result.read_bytes()
    if len(data) != 4:
        raise RuntimeError("Incomplete flash register read")
    return data


def enable_quad_reads(config_path: Path, config: bytes) -> None:
    jedec_id = read_flash_register(config_path, config, 0x9F)[:3]
    if jedec_id != GD25Q16C_ID:
        raise RuntimeError(f"Expected GD25Q16C flash ID c8 40 15, got {jedec_id.hex(' ')}")

    status1 = read_flash_register(config_path, config, 0x05)[0]
    status2 = read_flash_register(config_path, config, 0x35)[0]
    if (status1 & 0x01) or (status2 & 0x80):  # WIP and SUS.
        raise RuntimeError("Flash has a write or erase in progress or suspended")
    if status2 & QUAD_ENABLE:
        return

    status1 &= STATUS1_WRITABLE
    status2 = (status2 & STATUS2_WRITABLE) | QUAD_ENABLE
    write_config = bytearray(config)
    status_write_sequence = 6
    # Select the Quad Enable device command and poll WIP instead of using a fixed delay.
    pack_into("<BBH", write_config, 0x10, 1, 1, 0)
    pack_into("<BBHI", write_config, 0x14, 1, status_write_sequence, 0, status1 | (status2 << 8))
    pack_into("<I", write_config, 0x70, 100)
    # After WREN, send CMD_SDR 0x01 and both status bytes on one pad.
    pack_into("<4I", write_config, FCB_READ_LUT + status_write_sequence * 16, 0x20020401, 0, 0, 0)
    configure_flash(config_path, write_config)

    verified1 = read_flash_register(config_path, config, 0x05)[0]
    verified2 = read_flash_register(config_path, config, 0x35)[0]
    if verified1 != status1 or (verified2 & STATUS2_WRITABLE) != status2:
        raise RuntimeError(f"Quad-enable status verification failed (SR1={verified1:#04x}, SR2={verified2:#04x})")


def program(loader_path: Path, image_path: Path) -> None:
    image = image_path.read_bytes()
    check(image)
    config = image[FCB_OFFSET:FCB_OFFSET + FCB_SIZE]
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
        payload.write_bytes(padded)

        command(ROM, "write-file", LOAD_ADDRESS, loader_path)
        command(ROM, "jump-address", LOAD_ADDRESS)
        wait_for_flashloader()
        if config[FCB_PAD_COUNT] == 4:
            enable_quad_reads(fcb, config)
        configure_flash(fcb, config)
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
