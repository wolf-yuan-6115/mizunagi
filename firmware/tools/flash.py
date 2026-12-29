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

"""Program and verify a Mizunagi XIP image, then reset the RT1010."""

import argparse
from enum import Enum, auto
from pathlib import Path
from struct import pack_into
import subprocess
import sys
from tempfile import TemporaryDirectory
from time import monotonic, sleep

from check_image import IMAGE_LIMIT, FCB_OFFSET, FCB_PAD_COUNT, FCB_READ_LUT, FCB_SIZE, check


ROM_ID = (0x1FC9, 0x0145)
LOADER_ID = (0x15A2, 0x0073)
ROM = ["sdphost", "--usb", ":".join(f"{value:#06x}" for value in ROM_ID)]
LOADER = ["blhost", "--usb", ":".join(f"{value:#06x}" for value in LOADER_ID)]
# Vendor usage and command report defined in src/usb/usb_hid.*.
MIZUNAGI_USAGE = (0xFF31, 1)
ENTER_DOWNLOADER = bytes((0x01, 0x02))
USB_WAIT_SECONDS = 10
BOOT_RESET = "Hold Boot, press and release Reset, then release Boot after reset."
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


class Mode(Enum):
    APPLICATION = auto()
    ROM = auto()
    FLASHLOADER = auto()


def hid_backend():
    if sys.platform == "linux":
        try:
            import hidraw
        except ModuleNotFoundError:
            # A single-backend build of cython-hidapi exports hidraw as hid.
            pass
        else:
            return hidraw
    import hid
    return hid


def find_target(hid) -> tuple[Mode, bytes] | None:
    targets = set()
    for device in hid.enumerate():
        if device["bus_type"] != 1:  # HIDAPI USB bus type.
            continue
        identity = (device["vendor_id"], device["product_id"])
        if identity == ROM_ID:
            targets.add((Mode.ROM, device["path"]))
        elif identity == LOADER_ID:
            targets.add((Mode.FLASHLOADER, device["path"]))
        elif ((device["usage_page"], device["usage"]) == MIZUNAGI_USAGE
              and device["manufacturer_string"] == "Mizunagi"
              and device["product_string"] in ("Mizunagi USB Audio", "Mizunagi Controls")):
            targets.add((Mode.APPLICATION, device["path"]))
    if len(targets) > 1:
        raise RuntimeError("More than one Mizunagi or RT1010 flashing device is connected. Connect one target.")
    return targets.pop() if targets else None


def enter_downloader(hid, path: bytes) -> None:
    device = hid.device()
    try:
        device.open_path(path)
        if device.send_feature_report(ENTER_DOWNLOADER) != len(ENTER_DOWNLOADER):
            raise OSError("incomplete HID command write")
    except OSError as error:
        raise RuntimeError(f"Could not request the Mizunagi ROM downloader over HID ({error}). "
                           f"Check HID permissions or use Boot and Reset. {BOOT_RESET}") from error
    finally:
        device.close()


def wait_for_mode(hid, mode: Mode, probe: list[str], failure: str) -> None:
    deadline = monotonic() + USB_WAIT_SECONDS
    last_error = ""
    while (remaining := deadline - monotonic()) > 0:
        target = find_target(hid)
        if target and target[0] == mode:
            try:
                result = subprocess.run(probe, capture_output=True, text=True, timeout=min(2, remaining), check=False)
                if result.returncode == 0:
                    return
                last_error = (result.stderr or result.stdout).strip()
            except subprocess.TimeoutExpired:
                last_error = f"{probe[0]} timed out"
        sleep(min(0.25, max(0, deadline - monotonic())))
    raise RuntimeError(f"{failure}\n{last_error}" if last_error else failure)


def prepare_target(hid, loader_path: Path) -> None:
    target = find_target(hid)
    if target is None:
        raise RuntimeError(f"No Mizunagi HID interface or RT1010 flashing device found. {BOOT_RESET}")
    mode, path = target
    if mode == Mode.APPLICATION:
        print("Requesting the ROM downloader over Mizunagi HID.", flush=True)
        enter_downloader(hid, path)
    if mode != Mode.FLASHLOADER:
        wait_for_mode(hid, Mode.ROM, [*ROM, "error-status"],
                      f"The RT1010 ROM downloader did not answer over USB. {BOOT_RESET}")
        command(ROM, "write-file", LOAD_ADDRESS, loader_path)
        command(ROM, "jump-address", LOAD_ADDRESS)
    wait_for_mode(hid, Mode.FLASHLOADER, [*LOADER, "get-property", "1"],
                  "The RT1010 RAM flashloader did not answer over USB")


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
    if erase_size > IMAGE_LIMIT:
        raise ValueError("Image erase range overlaps persistent settings")
    padded = image.ljust(erase_size, b"\xff")
    with TemporaryDirectory(prefix="mizunagi-flash-") as directory:
        staging = Path(directory)
        fcb = staging / "fcb.bin"
        payload = staging / "image.bin"
        readback = staging / "readback.bin"
        payload.write_bytes(padded)

        prepare_target(hid_backend(), loader_path)
        if config[FCB_PAD_COUNT] == 4:
            enable_quad_reads(fcb, config)
        configure_flash(fcb, config)
        command(LOADER, "flash-erase-region", XIP_BASE, hex(erase_size))
        command(LOADER, "write-memory", XIP_BASE, payload)
        command(LOADER, "read-memory", XIP_BASE, hex(erase_size), readback)
        if readback.read_bytes() != padded:
            raise RuntimeError("Flash readback differs from the image")
    print(f"Verified {erase_size} bytes at {XIP_BASE}. Requesting reset.", flush=True)
    command(LOADER, "reset")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("flashloader", type=Path, help="NXP RT1010 ivt_flashloader.bin")
    parser.add_argument("image", type=Path, help="Mizunagi XIP binary")
    args = parser.parse_args()
    try:
        program(args.flashloader.resolve(), args.image.resolve())
    except (ImportError, OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
