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

from contextlib import ExitStack
import io
from itertools import chain, repeat
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch

import flash


def usb_device(path, identity, **metadata):
    return dict(path=path, vendor_id=identity[0], product_id=identity[1], bus_type=1,
                **metadata)


class FlashTest(unittest.TestCase):
    def setUp(self):
        self.hid = Mock()
        self.app = usb_device(b"app", (0x1209, 0x51EA), usage_page=0xFF31, usage=1,
                              manufacturer_string="Mizunagi", product_string="Mizunagi USB Audio")
        self.rom = usb_device(b"rom", flash.ROM_ID)
        self.loader = usb_device(b"loader", flash.LOADER_ID)
        self.transport = self.hid.device.return_value
        self.events = []
        self.transport.send_feature_report.side_effect = self.send_report
        self.now = 0.0

        resources = ExitStack()
        self.addCleanup(resources.close)
        staging = Path(resources.enter_context(TemporaryDirectory()))
        self.image = staging / "app.bin"
        self.image.write_bytes(bytes(flash.FCB_OFFSET + flash.FCB_SIZE))
        self.loader_image = staging / "loader.bin"
        self.loader_image.write_bytes(bytes((0xD1, 0, 0x20)))
        resources.enter_context(patch.object(flash, "check"))
        resources.enter_context(patch.object(flash, "hid_backend", return_value=self.hid))
        resources.enter_context(patch.object(flash, "command", side_effect=self.command))
        resources.enter_context(patch.object(flash, "monotonic", side_effect=lambda: self.now))
        resources.enter_context(patch.object(flash, "sleep", side_effect=self.advance))
        self.probe = resources.enter_context(patch.object(flash.subprocess, "run", side_effect=self.run_probe))
        resources.enter_context(patch("sys.stdout", new=io.StringIO()))

    def present(self, *scans):
        self.hid.enumerate.side_effect = chain(scans, repeat(scans[-1]))

    def advance(self, seconds):
        self.now += seconds

    def send_report(self, report):
        self.events.append(("hid", report))
        return len(report)

    def run_probe(self, args, **kwargs):
        self.events.append(tuple(args))
        return subprocess.CompletedProcess(args, 0, "", "")

    def command(self, tool, operation, *args):
        self.events.append((*tool, operation))
        if tool == flash.LOADER:
            if operation == "write-memory" and args[0] == flash.XIP_BASE:
                self.payload = args[1].read_bytes()
            if operation == "read-memory" and args[0] == flash.XIP_BASE:
                args[2].write_bytes(self.payload)

    def program(self):
        flash.program(self.loader_image, self.image)

    def test_profile_sectors_are_reserved(self):
        self.image.write_bytes(bytes(flash.IMAGE_LIMIT + 1))
        with self.assertRaisesRegex(ValueError, "persistent settings"):
            self.program()
        self.assertFalse(self.events)
        self.image.write_bytes(bytes(flash.IMAGE_LIMIT))
        self.present([self.loader])
        self.program()
        self.assertEqual(len(self.payload), flash.IMAGE_LIMIT)

    def test_running_device_enters_rom_then_flashloader(self):
        custom_id_app = dict(self.app, vendor_id=0x4321, product_id=0x8765)
        unrelated_hid = dict(self.app, path=b"other", usage=3)
        self.present([custom_id_app, unrelated_hid], [], [self.rom], [], [self.loader])
        self.program()
        self.transport.open_path.assert_called_once_with(b"app")
        self.transport.close.assert_called_once()
        self.assertEqual(self.events[:5], [
            ("hid", b"\x01\x02"), (*flash.ROM, "error-status"),
            (*flash.ROM, "write-file"), (*flash.ROM, "jump-address"), (*flash.LOADER, "get-property", "1"),
        ])
        self.assertIn((*flash.LOADER, "flash-erase-region"), self.events)

    def test_starts_directly_in_rom(self):
        self.present([self.rom], [self.rom], [self.loader])
        self.program()
        self.hid.device.assert_not_called()
        self.assertEqual(self.events[0], (*flash.ROM, "error-status"))
        self.assertIn((*flash.ROM, "write-file"), self.events)

    def test_starts_directly_in_ram_flashloader(self):
        self.present([self.loader])
        self.program()
        self.hid.device.assert_not_called()
        self.assertEqual(self.events[0], (*flash.LOADER, "get-property", "1"))
        self.assertIn((*flash.LOADER, "flash-erase-region"), self.events)
        self.assertFalse(any(event[0] == "sdphost" for event in self.events))
        self.assertEqual(self.events[-2:], [(*flash.LOADER, "read-memory"), (*flash.LOADER, "reset")])

    def test_readback_mismatch_skips_reset(self):
        self.present([self.loader])

        def corrupt_readback(tool, operation, *args):
            self.command(tool, operation, *args)
            if operation == "read-memory":
                args[2].write_bytes(b"corrupt")

        flash.command.side_effect = corrupt_readback
        with self.assertRaisesRegex(RuntimeError, "Flash readback differs"):
            self.program()
        self.assertNotIn((*flash.LOADER, "reset"), self.events)

    def test_permission_failure_leaves_flash_untouched(self):
        self.present([self.app])
        self.transport.open_path.side_effect = PermissionError("permission denied")
        with self.assertRaisesRegex(RuntimeError, "Check HID permissions"):
            self.program()
        self.transport.send_feature_report.assert_not_called()
        self.assertEqual(self.events, [])

    def test_rom_timeout_leaves_flash_untouched(self):
        self.present([self.app], [])
        with self.assertRaisesRegex(RuntimeError, "ROM downloader did not answer"):
            self.program()
        self.assertEqual(self.events, [("hid", b"\x01\x02")])

    def test_unresponsive_flashloader_leaves_flash_untouched(self):
        self.present([self.loader])
        self.probe.side_effect = lambda args, **kwargs: subprocess.CompletedProcess(args, 1, "", "denied")
        with self.assertRaisesRegex(RuntimeError, "RAM flashloader did not answer"):
            self.program()
        self.assertEqual(self.events, [])

    def test_ambiguity_before_or_during_handoff(self):
        self.present([self.app, self.rom])
        with self.assertRaisesRegex(RuntimeError, "More than one"):
            self.program()
        self.assertEqual(self.events, [])

        self.present([self.app], [self.rom, dict(self.rom, path=b"another-rom")])
        with self.assertRaisesRegex(RuntimeError, "More than one"):
            self.program()
        self.assertEqual(self.events, [("hid", b"\x01\x02")])

    def test_validates_inputs_before_touching_usb(self):
        self.loader_image.write_bytes(b"invalid")
        with self.assertRaisesRegex(ValueError, "Expected an RT1010 IVT"):
            self.program()
        self.hid.enumerate.assert_not_called()

    def test_older_firmware_can_use_manual_recovery(self):
        self.present([dict(self.app, usage_page=0, usage=0)])
        with self.assertRaisesRegex(RuntimeError, "Hold Boot, press and release Reset"):
            self.program()
        self.assertEqual(self.events, [])


if __name__ == "__main__":
    unittest.main()
