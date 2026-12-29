<!--
Mizunagi firmware and web app for the USB-C headphone DAC
Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
SPDX-License-Identifier: AGPL-3.0-or-later

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU Affero General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU Affero General Public License for more details.

You should have received a copy of the GNU Affero General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.
-->

# Mizunagi firmware

Firmware for the Mizunagi USB Audio Class 2 headphone DAC. It plays 16-bit, packed 24-bit, and 32-bit stereo PCM from 44.1 to 384 kHz over high-speed USB. At full speed the device enumerates, but audio stays off.

**Hardware qualification is pending.** The default build is for bench use, with the headphone amp enabled and output up to 0 dB. See the [remaining checks](AGENTS.md#hardware-qualification-pending).

## Build and test

Install Arm GNU Toolchain 14.2.Rel1, CMake 3.25 or newer, Ninja, Just, West, Python 3.10 or newer, and a native C++20 compiler. Add the Arm tools to `PATH` or set `ARM_GNU_ROOT` to the toolchain directory containing `bin/`.

```sh
just bootstrap
just test
just build
```

The image is written to `build/firmware/mizunagi.bin`. Pass CMake options after `just build`. They persist until you change them or run `just build --fresh`.

| Option | Default | Purpose |
| --- | --- | --- |
| `-DMIZUNAGI_AMP_ENABLED` | `ON` | Set `OFF` for checks without headphone output. |
| `-DMIZUNAGI_MAX_VOLUME_CODE` | `0` | Limit the maximum volume in 0.5 dB steps below 0 dB. `120` is −60 dB. |
| `-DMIZUNAGI_USB_CDC` | `OFF` | Add a USB serial port for diagnostics. |
| `-DMIZUNAGI_ITCM` | `ON` | Set `OFF` to run from flash only, for comparison or recovery. This disables saving settings. |

See [`AGENTS.md`](AGENTS.md#build-configuration) for the other options and release requirements.

### GitLab CI downloads

Each firmware job produces a ZIP with `ivt_flashloader.bin` and one bench firmware image. Choose the image by its filename.

| Firmware | USB CDC | ITCM |
| --- | --- | --- |
| `mizunagi.bin` (default) | Off | On |
| `mizunagi-cdc.bin` | On | On |
| `mizunagi-no-itcm.bin` | Off | Off |
| `mizunagi-cdc-no-itcm.bin` | On | Off |

## Flash via ROM USB

Connect one board and run:

```sh
just flash
```

This builds the firmware, switches the board to the ROM downloader, writes and verifies the image, and restarts the board. The first run also downloads and builds the flashing tools.

If the board does not respond or runs older firmware, hold Boot, press and release Reset, wait a moment, then release Boot. Run `just flash` again.

On Linux, add this rule to `/etc/udev/rules.d/70-mizunagi.rules`, reload the udev rules, and reconnect the board. Change the IDs if your build uses a custom VID and PID.

```udev
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", ATTRS{idVendor}=="1209", ATTRS{idProduct}=="51ea", ATTRS{manufacturer}=="Mizunagi", TAG+="uaccess"
```

Your user also needs access to the NXP devices `1fc9:0145` and `15a2:0073`. See the [NXP Linux USB setup](https://spsdk.readthedocs.io/en/stable/examples/_knowledge_base/installation_guide.html#usb-under-linux).

To use your own flashloader or image, run `just flash /path/to/ivt_flashloader.bin /path/to/image.bin`.

## USB playback formats

All eight sample rates support each format. The host chooses the USB AudioStreaming alternate setting. Setting 0 closes the stream.

| Setting | Stereo PCM | ALSA format | Maximum packet at 384 kHz |
| --- | --- | --- | --- |
| 1 | 32-bit | `S32_LE` | 392 bytes |
| 2 | Packed 24-bit | `S24_3LE` | 294 bytes |
| 3 | 16-bit | `S16_LE` | 196 bytes |

The firmware left-aligns narrower samples in 32-bit words and fills the low bits with zeros before metering, EQ, and I²S output. A format change starts a new playback session.

The app shows the USB bit depth chosen by the host, which can differ from the source file. HID diagnostic page 0 reports it at payload byte 30, or zero when the stream is closed. Older firmware returns a 30-byte payload and supports only 32-bit PCM.

## Controls and LEDs

- **Volume Up/Down** changes the level by 1 dB. Hold to repeat.
- **Mode** switches the LEDs between the VU meter (default) and the volume bar.

Each of the ten LEDs covers 10 percentage points on a cubic scale matching the Linux mixer, where −60 dB is 10% and 0 dB is 100%. A steady peak at one-eighth of full scale lights five LEDs on the VU meter.

All LED modes share a 120 Hz refresh clock (9, 8, 8 ms intervals), including the boot sweep, mode intros, volume fades and blinks. The VU meter displays each stereo peak without attack or release smoothing. Only changed frames are sent at 800 kbit/s (300 µs for ten LEDs). Suspend can blank the strip immediately after the latch interval.

LPSPI2 generates the pulses on GPIO_AD_01 using active-low PCS1 and the board inverter. DMA queues pairs of SPI frames. The first selects PCS1 for the high pulse and the second selects an unrouted PCS0 for the remaining time. Verify the nominal 322 ns and 890 ns high pulses at the first LED during playback. Hardware validation is pending.

## EQ and live meters

The [web app](../app/README.md) edits the EQ and shows live levels over USB HID. The device stores five profiles of ten filters each, plus the profile to load at startup. Edits apply immediately but are lost on reboot unless saved.

At high speed, a VU subscription sends input report 2 on each 120 Hz LED refresh, including while idle or muted. Flag bit 3 marks the final display frame after dimming. Payload bytes 8–37 (report bytes 24–53) contain ten RGB triples in LED index order, with channel values from 0 to 51. Bytes 5–7 stay zero. Flag bit 0 independently marks valid audio levels in bytes 0–4. Without PCM those bytes and bit 0 are zero. One-shot requests still require valid audio.

The spectrum stays at 60 Hz with two reports per frame. Capabilities page 2 gives the spectrum rate at payload byte 5 and the VU/LED rate at byte 23.

Settings occupy the last 8 KiB of flash. `just flash` preserves them, but a whole-chip erase deletes them.

For the HID protocol, see the [report definitions](src/usb/protocol.hpp), [capability pages](src/usb/capabilities.cpp), and [command dispatcher](src/usb/control.cpp).

## Diagnostics

Connect a 3.3 V UART adapter with its RX to TP6, TX to TP7, and ground to TP2. Use 115200 baud, 8N1, without flow control. Builds with `MIZUNAGI_USB_CDC=ON` offer the same console over USB when the terminal asserts DTR.

| Command | Output or action |
| --- | --- |
| `help` | List the available commands. |
| `status` | Overall USB, jack, playback, DAC, and amp state. |
| `dac info` / `dac dump` / `dac lock` | Chip ID, register values, or DPLL lock and measured sample rate. |
| `power status` | Power sequencing phase and rail states. |
| `usb status` | USB connection state and event counters. |
| `audio stats` | Buffer fill and error counts since boot. |
| `audio timing` | Packet, frame, and interrupt timing for the latest playback run. |
| `temp` | MCU temperature. |
| `log level debug` / `log level info` | Change log verbosity until reboot. |
| `reboot` | Shut down audio and restart. |

DAC commands return `DAC off` unless audio is playing.

For a dropout, capture the `Stream faults` log line and the timing line after it. In the timing line, `missing` counts frames that arrived too late for playback. `rearm` and `refill` are the longest USB and DMA service times in CPU cycles, where 400,000 cycles is 1 ms.
