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

Mizunagi is a USB Audio Class 2 stereo headphone DAC. The private bench build advertises 32-bit stereo PCM at 44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz over high-speed USB. At full speed the device enumerates in an idle configuration.

The default bench build enables the headphone amp during playback with a confirmed plug, valid USB power and stable DAC lock. Hardware qualification, including VBUS recovery, is pending. Use `just build -DMIZUNAGI_AMP_ENABLED=OFF` for amp-off checks.

An existing CMake cache retains the previous amp setting. Use `just build -DMIZUNAGI_AMP_ENABLED=ON` to enable headphone output in that build.

The default bench image exposes the full DAC range up to 0 dB. Playback starts at −60 dB or the current volume if quieter, then ramps to the selected level. Set `MIZUNAGI_MAX_VOLUME_CODE` to limit the maximum level.

The initial volume is 10% of the configured DAC step range, rounded to the nearest step. The USB host can override it within the configured limit. Tap Volume Up or Down for a 1 dB step. Hold either button for 400 ms after the first step to repeat every 100 ms. The LEDs default to the VU meter and briefly show the volume bar when the volume changes. Press Mode to switch between the two displays.

Both displays use a cubic volume scale with one LED per 10 percentage points. The volume bar follows the Linux mixer scale, where −60 dB is 10% and 0 dB is 100%. The Aurora VU meter uses jade for LEDs 1–5, blue for 6–8 and pink for 9–10. A steady peak at one-eighth of full scale lights five LEDs.

The VU meter samples the stereo PCM peak before DAC attenuation every 17 ms. It smooths the bar length with a 20 ms attack and a 40 ms release, with no separate peak marker. Normal LED transfers are at least 34 ms apart. Suspend can still blank the LEDs immediately after the latch interval.

## Build and test

Install Arm GNU Toolchain 14.2.Rel1, CMake 3.25 or newer, Ninja, Just, West, Python 3.10 or newer, and a native C++20 compiler for host tests. Add the Arm tools to `PATH` or set `ARM_GNU_ROOT` to the toolchain directory containing `bin/`.

```sh
just bootstrap
just test
just build
```

Both host tests and firmware use the CMSIS-DSP sources from the pinned SDK checkout. The firmware image is `build/firmware/mizunagi.bin`. The ELF and map file are in the same directory.

`just build` reports flash and RAM usage on every successful run. Flash usage is the binary image size, including boot headers and padding. RAM usage includes the reserved 8 KiB stack in DTCM, DMA buffers in OCRAM and the runtime vectors and code in ITCM. Each region has its own capacity limit.

By default, reset runs from flash and the SDK copies the USB controller, PCM, feedback and timing-critical interrupt code into the existing 32 KiB ITCM bank. Startup copies the vector table into ITCM before enabling the audio and USB peripherals. The ROM boot table remains at flash offset `0x2000`. Foreground code normally runs from flash. The ITCM build places the NOR writer, enabled interrupt paths and their direct dependencies in RAM. The [RAM check](tools/check_ram.py) rejects direct relocations from ITCM and initialized data into XIP. This static check cannot verify all runtime pointers or hardware timing.

Use `just build -DMIZUNAGI_ITCM=OFF` for an XIP-only comparison or recovery image. It can load saved settings and preview edits. It disables flash writes and reclamation. Restore ITCM with `just build -DMIZUNAGI_ITCM=ON`. For a board comparison, keep the sample rate, CDC setting and workload the same. Check cold boot, USB enumeration and the `audio timing` maxima alongside the error counters in `audio stats`. The short 384 kHz bench runs below used ITCM. Cold power-on and extended playback checks remain pending.

Every build streams firmware logs from LPUART1 TX on TP6 and accepts diagnostic commands on RX at TP7. Connect a 3.3 V UART adapter's RX to TP6, TX to TP7, and ground to TP2. Open the terminal at 115200 baud, 8N1, with flow control disabled. The boot message and USB startup failures are available before USB enumeration.

Log lines show seconds since boot with millisecond precision, followed by the subsystem and severity. For example, `[    0.004] boot: [info] Mizunagi boot, headphone amp enabled`.

Use `just build -DMIZUNAGI_USB_CDC=ON` to add the **Mizunagi Diagnostics** USB serial port. Open the port with DTR asserted to receive live log messages. Use `-DMIZUNAGI_USB_CDC=OFF` to return to the default USB configuration.

### Diagnostic commands

Send one command per line over UART or USB using Enter. Replies go back to the port that received the command. Each reply line starts with `>` followed by a space, as in `> DAC off`. USB line coding is independent of the hardware UART. If an output queue fills, firmware may drop logs while command replies wait for space.

| Command | Output or action |
| --- | --- |
| `status` | Uptime, VBUS, jack confirmation, USB and playback state, DAC readiness, and amp request. |
| `dac info` | ES9018K2M chip ID and silicon revision. |
| `dac dump` | Address and value of each documented DAC register, one per line. |
| `dac lock` | DPLL lock and measured sample rate calculated with the nominal 80 MHz DAC clock. |
| `power status` | Sequencing phase and requested rail, MCLK, reset, and amp states. |
| `usb status` | Bus speed, configuration, audio alternate setting, suspend state, VBUS and selected sample rate. Counters since boot include VBUS edges, ignored startup dips, VBUS interruptions (`stops`), USB resets, resumes and LED errors. |
| `audio stats` | PCM buffer fill, underruns, overruns, malformed packets, USB errors, and stream faults. |
| `audio timing` | USB packets and intervals, frame counts, and maximum interrupt times for the current or most recent SAI run. |
| `temp` | Factory-calibrated MCU die temperature in degrees Celsius. |
| `log level debug` / `log level info` | Change log verbosity for both outputs until reboot. |
| `reboot` | Disable the amp, complete audio power-down, and restart the MCU. |

The PCM ring holds 2,048 stereo frames. Playback starts consuming PCM after three DMA blocks have queued (about 3 ms). USB feedback targets two blocks (about 2 ms). At 192 kHz the prefill is 576 frames and the target is 384 frames. At 384 kHz they are 1,152 and 768 frames respectively. Expect the instantaneous count in `audio stats` to fluctuate as DMA reads one block at a time.

For a dropout, capture the `Stream faults` line and the timing line that follows it. The first names the fault, and the second preserves the measurements before automatic recovery. Each SAI start resets `audio timing`. The error counts in `audio stats` accumulate until reboot.

- `OUT` compares packets written to the ring with elapsed 125 µs USB intervals. Allow for a packet at the sampling boundary. A growing deficit means fewer usable packets reached the ring. Check malformed packets and overruns too.
- `rx` counts frames written to the ring. `need` counts frames requested by DMA after prefill. `missing` counts individual frames unavailable at refill. During steady playback, queued frames equal `rx - need + missing`. At 192 kHz expect about 24 frames per interval.
- `rearm` measures the longest time from USB interrupt handler entry through the OUT rearm attempt for an accepted packet. It excludes time waiting for the interrupt to run. `refill` measures the longest DMA block service time including preemption. Both are in CPU cycles. At 400 MHz, 50,000 cycles equal one USB interval and 400,000 cycles equal 1 ms.

The DAC commands return `DAC off` at idle. For live DAC readings, start high-speed playback first. At full speed, the diagnostics are available and the DAC remains off.

The firmware checks the DAC mute bits and both attenuation registers after writes. At info level it logs the DPLL bandwidth register, mute changes and attenuation codes 120, 60 and 0. On lock loss during playback, the error log reports GPIO2 and DAC status at shutdown. When a falling edge was captured, it also reports the audio PLL, SAI, FIFO, DMA and VBUS state at that edge.

### USB HID controls

**Mizunagi Controls** enumerates at both USB speeds. The vendor-defined collection uses usage page `0xFF31` and usage `0x01`. See the [report definitions](src/usb/protocol.hpp), [capability pages](src/usb/capabilities.cpp) and [foreground command dispatcher](src/usb/control.cpp) for protocol revision 1. Diagnostics remain available with CDC disabled. For reboot or downloader entry, send the two-byte Feature report below.

| Feature report bytes | Action |
| --- | --- |
| `01 01` | Shut down audio and reboot into Mizunagi. |
| `01 02` | Shut down audio and enter the RT1011 ROM downloader. |

### EQ and live meters

Five slots each hold ten stereo-linked filters and an automatic or manual preamp. Start with `GET_EQ_STATE` and read both pages of working slot 0. Use `PREVIEW` to hear changes, then `SAVE_PROFILE` to keep them. Selecting a profile reloads the saved copy. `SET_STARTUP` persists the boot slot independently. Closing a client leaves the working EQ active.

A single measurement client can request stereo RMS and peak levels and a 96-band, 20 Hz–20 kHz spectrum. Both streams target 60 frames per second at every supported sample rate. High-speed HID polls every 2 ms for one VU report and two spectrum reports per frame. Choose pre-EQ or post-EQ for each stream. Renew the desired mask every 500 ms. After 1,500 ms without renewal each stream stops independently. The local LED peak display remains separate. A one-shot needs no heartbeat.

The EQ uses stereo state-variable sections for low-frequency precision. A dedicated loop handles peaking and notch sections. During measurement, the working PCM stays in DTCM and the interrupt combines VU accumulation with spectrum capture when both taps match. The foreground decimates only the analysis copy. It separates the centre tap from the symmetric half-band FIR pairs, retaining the 31- and 95-tap responses. Nine 256-point CMSIS-DSP complex FFTs per frame combine stereo power over different frequency ranges. Each band uses the shortest available window covering at least two FFT bins. Low bass still responds more slowly because it needs longer windows to separate nearby frequencies.

The settings journal occupies the last two 4 KiB sectors at flash offsets `0x1FE000` and `0x1FF000`. Each 256-byte page stores one profile or the startup choice with a generation and CRC-32. Boot selects the newest valid page per key. An empty slot defaults to flat. The linker, image checker and flasher reserve both sectors. A whole-chip erase deletes them.

A normal save ramps PCM down, waits for the DMA handoff to zeros, programs and verifies one page, then ramps PCM up at the current position. The DAC mute state, stream, rails and amp request stay unchanged during a healthy save. A safety fault still overrides playback. An unchanged save skips the write. The device reclaims space with the audio rails off and playback closed. If the journal fills during continuous playback, keep the RAM edits and retry once space is available. The target gap below 10 ms requires a dummy-load measurement.

### Verification and remaining board work

Host tests compare all six filters against double-precision direct-form equations at all eight rates using impulse, step and sweep inputs. The largest absolute difference in the tested vectors was 0.000014138 of full scale against a threshold of 0.0001. A +6 dB peaking section at 20 Hz and Q 10 measured +6.015 dB with 384 kHz input. Separate checks cover flat bypass, clipping, a ten-band combined boost, transitions and channel isolation. Simulated playback at each rate produced 120 VU frames and 120 complete spectra over two seconds. A separate 384 kHz simulation serviced one FFT per millisecond and one HID report per 2 ms. All 60 spectrum pairs and 60 VU reports from the first second arrived without a sequence gap. A half-scale 1 kHz sine in opposite stereo polarity measured −9 dBFS RMS and −6 dBFS peak. The spectrum distinguished 20.75 Hz and 22.4 Hz in adjacent bands in separate runs at 48 kHz. Results depend on bin alignment. The half-scale 20 Hz and 20 kHz edge probes measured −11 and −10 dBFS in their respective end bands.

The local Arm GNU 16.2.0 MinSizeRel builds passed the image checks for all combinations of CDC, ITCM and single-pad or quad reads. The following sizes in bytes include the reserved 8 KiB stack. Regenerate the map and inspect compiler `.su` files for the chosen toolchain.

| ITCM build | Image | ITCM | DTCM | OCRAM |
| --- | ---: | ---: | ---: | ---: |
| CDC off | 84,068 | 28,672 | 28,720 | 62,464 |
| CDC on | 86,764 | 31,744 | 31,864 | 63,584 |
| Capacity | 2,088,960 | 32,768 | 32,768 | 65,536 |

**384 kHz board results with the earlier 30 Hz firmware.** With CDC, ITCM and quad reads enabled, two short stereo music playback tests ran with ten nonzero bands, automatic preamp, a 500 ms heartbeat and periodic diagnostic reads. The host counted complete spectrum pairs within each timed window.

| Temporary EQ | Meter sources | Duration | VU readings | Valid spectra |
| --- | --- | ---: | ---: | ---: |
| Five low and five high shelves | Pre-EQ VU and post-EQ spectrum | 20 s | 600 | 599 |
| Eight peaks and two shelves | Both post-EQ | 60 s | 1,800 | 1,799 |

Both runs had zero sequence gaps, invalid frames, capture drops, missed analysis deadlines, clips, underruns, overruns and USB transfer errors. The maximum DMA refill across both runs was 245,483 cycles (61.4% of the 1 ms budget, including preemption). The stack watermark indicated at least 4,156 untouched bytes. Before optimization the 60-second mixed-filter run reached 374,275 cycles, dropped 8,667 capture blocks and produced no usable spectra.

**Full hardware qualification is pending.** Complete the following checks before enabling the qualification flag. Compare baseline and fully loaded playback at 44.1 and 384 kHz. Run the 30-minute high-rate soaks with both streams, rapid edits and diagnostics. Read diagnostic page 2 for stack margin and peak cycles, page 1 for USB and audio errors, and EQ state for analysis drops. At 384 kHz a 384-frame refill has about 400,000 cycles including preemption. Check sustained 60 Hz delivery, suspend and disconnect, hardware fault response during writes, power-cut recovery and update retention. Measure the save gap from first attenuation through full recovery on I²S and analog output.

## Flash via ROM USB

Connect one target board and run `just flash`. The flasher asks running Mizunagi firmware to enter the ROM downloader over HID. If the board is already in the ROM downloader or the RAM flashloader, flashing starts at that stage.

`just flash` builds the firmware with the current CMake settings. The first run uses Python's `venv` and `pip` to install NXP SPSDK and HIDAPI under `build/`, fetches the pinned SDK if needed, and builds and packages the RT1010 RAM flashloader. Later runs reuse the installation and build incrementally.

```sh
just flash
```

On Linux, grant your user access to the running firmware's `hidraw` device and to the NXP devices `1fc9:0145` and `15a2:0073`. For the default bench image, add the following rule to `/etc/udev/rules.d/70-mizunagi.rules`, reload the udev rules, and reconnect the board. Use your configured VID and PID for a custom image. [HIDAPI rules](https://github.com/libusb/hidapi/blob/master/udev/69-hid.rules) · [NXP Linux USB setup](https://spsdk.readthedocs.io/en/stable/examples/_knowledge_base/installation_guide.html#usb-under-linux)

```udev
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", ATTRS{idVendor}=="1209", ATTRS{idProduct}=="0001", ATTRS{manufacturer}=="Mizunagi", TAG+="uaccess"
```

For older firmware or manual recovery, hold Boot, press and release Reset, and keep Boot held until reset releases. Then run `just flash`.

Release Boot before flashing. Once the readback matches the image, the script requests a reset through the RAM flashloader so the board boots from flash.

To use your own RT1010 flashloader and SPSDK tools on `PATH`, run `just flash /path/to/ivt_flashloader.bin`. Pass a firmware image as the second argument to flash that file.

See `AGENTS.md` for [build options](AGENTS.md#build-configuration), the [board reference](AGENTS.md#board-requirements), and the [hardware qualification checklist](AGENTS.md#hardware-qualification-pending).
