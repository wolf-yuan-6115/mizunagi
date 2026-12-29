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

# Mizunagi firmware development

The application uses C++20. Use CMake with Ninja for builds, Just for development commands, and West for the pinned MCUXpresso SDK workspace. V1 targets signed stereo PCM with 16, 24, or 32 valid bits at 44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz over high-speed USB Audio Class 2.

## License headers

Start each new project file in `firmware/` that supports comments with the AGPL notice at the top of [LICENSE-SOFTWARE](../LICENSE-SOFTWARE). Use the file's comment syntax, keep any required shebang first, and preserve existing copyright notices and the `AGPL-3.0-or-later` identifier. Include tests, tools, templates, configuration, and documentation. Leave generated files and third-party dependencies alone.

## Commits

Use a single Conventional Commit subject such as `feat: add USB audio feedback`. Leave the commit body empty. Commit each coherent, independently verified milestone as soon as its checks pass. Check the staged paths before committing. Keep generated images, build directories, and dependency checkouts. Record board checks as pending until measured on an assembled board.

## Build configuration

`just bootstrap` uses `west.yml` to fetch the SDK repositories into `.deps/sdk`. The `mcuxsdk-manifests` revision selects the NXP release, and the import list selects the components to fetch. To try the latest SDK snapshot locally, set the revision to `main` and rerun `just bootstrap`. To override a component revision, define a project in `west.yml` with the same name and its checkout path, URL, and desired revision.

Each firmware link checks the binary's FlexSPI Configuration Block (FCB), IVT, and reset vectors. CMake options go after `just build`. Use `just build --fresh` when switching compilers or to restore the private bench defaults.

With a fresh CMake cache, `just build` produces a private bench image with USB VID/PID `1209:51EA`, all eight rates enabled, headphone output enabled, and a 500 mA bus-powered descriptor. The DAC starts at −60 dB or the current volume if it is quieter. The configured volume limit applies throughout startup.

| CMake option | Purpose |
| --- | --- |
| `MIZUNAGI_FLASH_QUAD` | Use quad-output reads on the GD25Q16CEIGR at 30 MHz by default. Set `OFF` for single-lane board bring-up or recovery. |
| `MIZUNAGI_RATE_MASK` | Hex bit mask in ascending sample-rate order, starting with 44.1 kHz at bit 0. Default `0xff`. Use `0x02` for 48 kHz-only bring-up. |
| `MIZUNAGI_USB_VID` and `MIZUNAGI_USB_PID` | Authorized four-digit hexadecimal USB IDs with a `0x` prefix. |
| `MIZUNAGI_AMP_ENABLED` | Enable headphone output during playback. Defaults to `ON`. Set `OFF` for initial board checks until jack polarity is confirmed. |
| `MIZUNAGI_JACK_INSERTED` | Defaults to `HIGH`, measured on the first assembled board. Set `LOW` for a jack that closes on insertion. Confirm polarity on each board before enabling the amp. |
| `MIZUNAGI_MAX_VOLUME_CODE` | Minimum DAC attenuation code. The bench default `0` allows 0 dB. Set `120` for a −60 dB ceiling. |
| `MIZUNAGI_USB_POWER_MA` | Measured maximum configured VBUS current in mA, rounded up in the descriptor. |
| `MIZUNAGI_USB_CDC` | Add the CDC-ACM diagnostic console at both USB speeds. Defaults to `OFF`. |

Distributable images require `-DMIZUNAGI_RELEASE=ON`, an authorized VID/PID, the qualified headphone amp path, all eight rates enabled, and `-DMIZUNAGI_BOARD_QUALIFIED=ON` after the [hardware qualification checks](#hardware-qualification-pending) pass.

## Board requirements

MIMXRT1011DAE5A with 128 KiB FlexRAM, 2 MiB external boot flash, and an ES9018K2M DAC. Mizunagi is a bus-powered USB 2.0 high-speed device with stereo headphone output. The playback target is stereo PCM up to 32-bit / 384 kHz. Advertise each format in a release image after validating it on hardware.

### Pin configuration

Pin numbers refer to the MCU package. GPIO entries use ALT5 and GPIO1 with default IOMUXC GPR26 routing. Set output latches before enabling the drivers. Leave internal pulls disabled on externally biased control and detect signals.

| Signal | MCU pad (pin) | GPIO1 bit or mux | Firmware behavior |
| --- | --- | --- | --- |
| `HP_AMP_REQ` | GPIO_AD_06 (52) | 20 | Output, start low. High requests amp enable after playback qualification. Low disables the amp. |
| `HP_DET` | GPIO_AD_07 (51) | 21 | Input with external pull-up. Confirm the inserted level on the assembled board before enabling playback. |
| `8V_EN` | GPIO_AD_00 (60) | 14 | Output, start low. High powers both analog rails. |
| `DAC_AVDD_EN` | GPIO_11 (1) | 11 | Output, start low. High powers DAC AVCC and the 80 MHz oscillator. |
| `DAC_DVDD_EN` | GPIO_05 (8) | 5 | Output, start low. High powers the DAC's external 1.3 V core rail. Required at every rate with the fitted 80 MHz clock. |
| `DAC_MCLK_EN` | GPIO_AD_05 (55) | 19 | Output, start low. Intended active-high oscillator enable. Verify polarity and disabled behavior at bring-up. |
| `DAC_RESET_N` | GPIO_03 (10) | 3 | Output, start low. Low holds the DAC in reset or standby. |
| `DAC_SCL` | GPIO_02 (11) | LPI2C1_SCL ALT3, daisy 3 | Open drain, external pull-up, SION enabled. |
| `DAC_SDA` | GPIO_01 (12) | LPI2C1_SDA ALT3, daisy 3 | Open drain, external pull-up, SION enabled. |
| I²S BCLK | GPIO_06 (6) | SAI1_TX_BCLK ALT0 | SAI clock output. Hold low as GPIO while stopped. |
| I²S LRCK | GPIO_07 (5) | SAI1_TX_SYNC ALT0 | SAI frame clock output. Hold low as GPIO while stopped. |
| I²S data | GPIO_04 (9) | SAI1_TX_DATA00 ALT0 | SAI TX lane 0. Hold low as GPIO while stopped. |
| `DAC_GPIO1` | GPIO_08 (4) | 8 | Input, active-high automute status by default. Leave the MCU SAI MCLK mux disabled on this pad. |
| `DAC_GPIO2` | GPIO_00 (13) | 0 | Input, active-high DPLL lock by default. |
| Volume up | GPIO_AD_04 (56) | 18 | Active-low input. |
| Volume down | GPIO_AD_03 (57) | 17 | Active-low input. |
| Function button | GPIO_AD_02 (58) | 16 | Active-low input. |
| `RGB_DATA` | GPIO_AD_01 (59) | 15 | Inverted at the LED input. Drive high when idle. |

Use USB_OTG1's dedicated PHY pins. The DAC uses its own 80 MHz MCLK. The MCU uses a 24 MHz reference for its clocks. Use the internal low-speed clock if a 32.768 kHz clock is needed. Leave boot and debug straps in their hardware defaults.

### Playback lifecycle

Give one task ownership of audio GPIOs, DAC I²C, and SAI. USB and jack events update its requested state. Recheck that state before enabling or unmuting the amp. Playback requires a configured stream, a confirmed plug, and stable DAC lock. USB can enumerate with the audio path off.

#### Start or wake

1. Drive the audio power, clock, amp request, and DAC reset outputs low. Hold the I²S pins low, release the I²C bus, and configure DAC status pins as inputs.
2. Raise `DAC_AVDD_EN`, wait for AVCC, raise `DAC_DVDD_EN`, and wait for DVDD. Raise `DAC_MCLK_EN`. Keep reset asserted until both rails and MCLK have been stable for at least **1 ms**.
3. Raise `8V_EN` and wait for both analog rails and the I/V stage to settle. Keep `HP_AMP_REQ` low. Firmware has no rail-ready or amp-enable readback.
4. Release `DAC_RESET_N`. Check the DAC ID with bounded I²C retries, select 32-bit I²S, set both soft mutes, and write both volume registers. Prime SAI with zeros and start its clocks.
5. Wait for stable DPLL lock and the DAC output-bias ramp. On a cold start, time the ramp from reset release. If the bias was ramped to ground on a warm transition, set `0x0E[7]` and wait for the ramp again.
6. Recheck USB, jack, and lock. Raise `HP_AMP_REQ`, wait for amp enable and output settling, then clear soft mute and ramp up from the startup attenuation.

#### Stop, restart, and faults

1. For a normal stop, fade or soft-mute while PCM clocks are running, then feed zeros. For plug removal, lock loss, I²C failure, sustained underrun, or USB suspend/reset/disconnect, **drop `HP_AMP_REQ` immediately**. Perform the remaining steps while power and clocks permit.
2. Drive `HP_AMP_REQ` low and wait for the amp output to settle. For a normal idle transition, the rails can stay on through the optional idle retention period. To power down, clear `0x0E[7]` and keep MCLK, DAC rails, and analog rails on until the bias ramp to ground finishes. Keep SAI sending zeros if available.
3. Assert DAC reset. Stop SAI, return its pins to low GPIO, and lower `DAC_MCLK_EN`. The DAC standby target is MCLK stopped low. Lower `DAC_DVDD_EN`, wait the rail-off guard, then lower `DAC_AVDD_EN` and finally `8V_EN`.
4. If the stream returns after any rail is switched off, finish shutdown and wait the minimum off time before restarting. On a warm format change, leave the rails powered, mute and disable the amp, stop SAI/eDMA, flush audio and feedback state, retune, restart with zeros, and requalify lock before unmuting.

A VBUS sag can disable the amp in hardware while the MCU is still running. It can re-enable on recovery if the request stays high. Clear the request on USB/VBUS loss and run normal qualification before raising it again. Treat cable-pull shutdown as best effort. Keep the amp off in alt setting 0, with no plug, and during bootloader entry. Reinitialize the DAC after every hardware reset. If using the MCU watchdog, verify its reset restores the audio outputs to their externally biased off states.

During the first 100 ms after `8V_EN` rises, keep the amp off and allow sampled VBUS dips shorter than 5 ms to recover without restarting playback. A latched VBUS edge always triggers an immediate stop. Outside this startup window, respond to sampled VBUS loss immediately.

#### Initial timing constants

These are bring-up defaults. Verify rail, clock, and amp guards on the assembled board.

| Interval | Initial setting |
| --- | --- |
| AVCC enable → DVDD enable | 5 ms |
| DVDD enable → MCLK enable | 5 ms |
| MCLK enable → DAC reset release | 11 ms, including the required 1 ms after supplies and clock stabilize |
| Analog rail enable → DAC reset release | 25 ms |
| DAC ID response after reset release | 25 ms deadline |
| DPLL lock | 250 ms deadline, with 10 ms continuously locked |
| DAC bias ramp | 120 ms guard for the default ~105 ms ramp at 80 MHz |
| Amp request high → unmute | 35 ms, including the hardware enable delay of up to 28 ms |
| Amp request low → next power-down step | 5 ms |
| DVDD off → AVCC off | 5 ms |
| Fully off → cold restart | 100 ms minimum |
| Button or plug insertion debounce | 20 ms. Drop the amp request immediately on a removal edge. |
| Normal playback idle retention | Optional 500 ms before powering down. Keep the amp off during retention. |

### DAC control

Use **LPI2C1**, 7-bit address **`0x48`**, and 8-bit register indices. Start at 100 kHz. Use 400 kHz only after confirming rise times of 300 ns or less. Leave the bus released while the DAC is held in reset. Preserve reserved bits.

| Register | Firmware use |
| --- | --- |
| `0x01` | Write `0x80` for explicit 32-bit Philips I²S with input auto-detect disabled. |
| `0x07[1:0]` | Set both bits to soft-mute, clear both to unmute. Preserve the other bits. |
| `0x08` | Default `0x10` selects automute status on GPIO1 and DPLL lock on GPIO2. |
| `0x0C[7:4]` | Set I²S DPLL bandwidth to 10 and verify readback. Preserve the DSD field. The first board lost lock at 48 kHz with the default setting of 5. |
| `0x0E[7]` | Set for operating bias, clear to ramp outputs to ground. Default register value is `0x8A`. The ramp takes `4096 × 2^(n + 1) / MCLK` seconds, where `n = 0x0E[4:0]`. |
| `0x0F–0x10` | Left and right attenuation. Start at `0x78` (−60 dB). Each step adds 0.5 dB of attenuation, from `0x00` (0 dB) to `0xFF` (−127.5 dB). |
| `0x40` | Read-only status. `(value & 0x1C) == 0x10` identifies the DAC. Bit 0 is DPLL lock, bit 1 is automute status. |

Leave other registers at reset defaults for initial PCM playback. Keep audio soft mute and the DC bias ramp under separate control. Use DAC attenuation or digital gain for volume. The analog gain is fixed. Set the maximum volume from dummy-load measurements.

### PCM and USB streaming

- Configure SAI1 TX as clock provider. Send signed, MSB-first Philips I²S with two 32-bit slots per frame. LRCK is low for left and transitions one BCLK before the MSB. The DAC samples on rising BCLK. Align narrower samples to the MSB and zero-fill unused low bits.
- Generate exact `BCLK = 64 × Fs` using Audio PLL (PLL4) and the SAI1 dividers. Candidate PLL rates are 722.5344 and 786.432 MHz for the 44.1 and 48 kHz families. Divide each by 8 for the SAI1 root and by a further 4 for the top rate in each family. Stop SAI before changing dividers. Keep DAC MCLK running during a warm rate change.
- At 384 kHz, BCLK is 24.576 MHz. Verify BCLK duty and DAC input timing at 352.8 and 384 kHz before advertising either rate in a release image. The DAC requires 4.1 ns setup and 2 ns hold at rising BCLK.
- Use UAC2 asynchronous isochronous OUT with explicit feedback based on actual SAI consumption relative to USB timing. Provide a zero-bandwidth alternate setting. At high speed with a 125 µs interval, 384 kHz stereo in 32-bit subslots takes 384 B per interval nominally. Allow at least 392 B for one additional sample pair. Keep high-rate playback high-speed only and advertise only a separately validated full-speed profile.
- Use SAI TX eDMA with bounded ring or ping-pong buffers. Feed zeros during startup and underruns. At the top rate, 1 ms of stereo PCM takes 3,072 B before USB staging. Place USB and eDMA buffers in system-bus-accessible RAM. Use non-cacheable buffers or explicit cache maintenance with 32-byte Cortex-M7 cache lines. Reset buffer and feedback state on stream changes.
- Set the USB bus-powered descriptor from measured current and the applicable supply budget. Firmware has no CC current-advertisement input or PD negotiation. Include LEDs and amp load in the current budget. Check configured, unconfigured, and suspended draw, since a black LED frame still leaves LED idle current.

### Flash and recovery

The GD25Q16CEIGR is on FlexSPI A/SS0. Use the following ALT0 pad mapping.

| FlexSPI signal | Pad |
| --- | --- |
| A SS0_B | GPIO_SD_06 |
| A SCLK | GPIO_SD_10 |
| A DATA0 / DATA1 | GPIO_SD_09 / GPIO_SD_07 |
| A DATA2 / DATA3 | GPIO_SD_08 / GPIO_SD_11 |

- **Normal boot** uses BOOT_MODE `10`. For **ROM download** (`01`), hold Boot, press and release Reset, then keep Boot held until reset releases. Reset release is about 126 ms nominal after power is stable and Reset is released. ROM USB HID is `1FC9:0145` with default fuse settings. Use a RAM flashloader to program external NOR via ROM, or an external-NOR flash algorithm over SWD. Keep fuse defaults for initial development.
- **Debug** uses SWDIO on TP3 and SWCLK on TP4. TP1 is the 3.3 V reference and TP2 is GND. ROM UART is 3.3 V LPUART1 on TP6 TX and TP7 RX, GPIO_10 and GPIO_09 ALT0 with the SDK pin selections (daisy 1).
- **Image layout** uses XIP base `0x60000000`, FlexSPI Configuration Block at flash offset `0x400`, and IVT at `0x1000`. Flash size is 2 MiB with 24-bit addresses, 4 KiB erase sectors, and 256-byte program pages. JEDEC ID is `C8 40 15`. Start with a conservative single-pad read such as `0x03` at 30 MHz or below and internal sample-clock loopback.
- **Quad mode** requires QE, bit 1 of status byte 2. Read status bytes using `0x05` and `0x35`, send `0x06` (WREN), then write **both** bytes using `0x01`, preserving writable protection bits and setting QE. Poll WIP with a timeout. Read back and verify after a full power cycle. A one-byte status write clears QE on this flash.
- **In-application flash writes** run from RAM. Prevent XIP instruction and data accesses, including interrupt and DMA accesses, while flash is busy. Respect page and sector boundaries and make persistent updates recoverable after power loss.

`just flash` requests the ROM downloader over HID when Mizunagi is running. It then loads the flashloader into RAM or connects to a flashloader already running. For a quad image, it checks the JEDEC ID, sets nonvolatile QE if needed, and verifies both status bytes while preserving their protection bits. It uses the image's FCB to erase the 4 KiB sectors covered by the image, program external NOR, and compare the readback. After a match, it requests a reset through the RAM flashloader. Set QE before booting a quad image programmed over SWD. For initial single-lane boot and recovery, build with `just build -DMIZUNAGI_FLASH_QUAD=OFF`. [GD25Q16C datasheet](https://cdn.sparkfun.com/assets/learn_tutorials/1/7/9/1/gd25q16c_v3_2_20210513-1668164.pdf#page=17)

### Buttons, jack, and LEDs

Configure the three runtime buttons as active-low inputs early. Verify the volume-up button held through reset, since its pad can briefly drive high during reset. Boot and Reset are separate hardware buttons.

`HP_DET` reads high with the jack switch open and low when it closes to ground. Confirm which level means inserted on the fitted jack, and keep the amp off until that is known. Debounce insertion and use the removal edge to disable the amp.

For the ten SK6805-EC20 LEDs, send 24 bits per LED in **GRB**, MSB first, near 800 kbit/s. Begin with a black frame. The chain follows the LED row left to right with the component side facing you and the LED row at the top. Timing below is at the LED input, so invert it at the MCU pin.

| Symbol | LED input high | LED input low |
| --- | --- | --- |
| 0 | 0.2–0.4 µs | ≥0.7 µs |
| 1 | ≥0.7 µs | ≥0.2 µs |
| Latch | — | ≥200 µs |

Start with a 1.25 µs symbol and verify pulse widths at the first LED. Use a timing method that tolerates USB and audio interrupts. Limit brightness using the measured USB current budget.

Use colors for the boot sweep that are distinct from the live Volume and VU displays so the transition to the live mode is clear. Replay the sweep on USB resume. During USB bus suspend, turn off all LEDs and ignore runtime buttons. A new Mode press interrupts the sweep, mode intro, or VU volume overlay and starts the newly selected mode's intro.

Show the volume bar in green below 70% and red at or above 70%, including the temporary volume bar in VU mode. With the audio sink open and host mute active, blink the stored volume in green in either mode. With USB configured and the sink closed (alt setting 0), blink the stored volume in white regardless of host mute. Both blink cycles fade in over 200 ms, hold for 400 ms, fade out over 200 ms, and stay dark for 700 ms. Stop the white blink after 2 minutes. Start a new two-minute window when the sink closes or USB resumes with the sink closed.

While the sink is closed, runtime buttons wake the display for 5 seconds after the last press and perform their usual actions. After any Mode intro, show the steady volume bar until the wake interval ends, then return to the original white blink schedule if time remains. When the sink reopens, show the live mode the user last selected.

Reduce every RGB channel to 60% of its normal value after 3 minutes without activity while the sink is open or 1 minute while it is closed. Restore normal brightness and restart the timer on a runtime button press, USB audio control write or stream transition (including sink close and reopen), or confirmed jack insertion or removal. PCM levels continue to drive the VU meter during dimming.

Chip references for implementation details are the i.MX RT1010 reference manual and SDK pin mux definitions, ES9018K2M Rev. 3.7, and GD25Q16C Rev. 3.2.

## Hardware qualification pending

- Confirm ROM recovery and cold XIP boot in single-lane mode. With QE initially clear, flash a quad image over ROM USB, verify the readback, then power-cycle the board and confirm QE persists and cold boot uses all four flash data lines.
- Verify HID enumeration at both USB speeds with CDC off and on. Exercise both HID reset commands during playback and confirm the amp request drops, the rails shut down, and the off guard finishes before reset. Confirm that bootloader entry enumerates as `1FC9:0145` with the amp off and that `just flash` completes from the running firmware. With Boot released, verify that the automatic reset boots the new image.
- With the amp disabled, confirm oscillator enable polarity and startup, both analog rails, rail and reset guards, DPLL lock, and jack polarity. Scope I²S and check left/right routing at each advertised rate with known samples that exercise the low-order bits. At 352.8 and 384 kHz, verify BCLK duty cycle and at least 4.1 ns setup and 2 ns hold at the DAC's rising BCLK edge. [ES9018K2M audio timing](https://www.esstech.com/wp-content/uploads/2024/09/ES9018K2M-Datasheet-v3.7.pdf#page=30)
- On Linux, confirm `480M` in `lsusb -t`. Use ALSA hardware playback (`hw:`) with `S16_LE`, `S24_3LE`, and `S32_LE` and two channels at all eight rates. Switch depths at a fixed rate and confirm the app follows each change. Soak at 352.8 and 384 kHz for 30 minutes each. Use USB captures to check feedback, packet size, and uninterrupted playback while changing volume and LEDs. Inspect `mizunagi::counters` over SWD for USB transfer errors, malformed packets, ring overruns, underrun blocks, stream faults, VBUS latch events, and LED DMA errors. Record macOS and Windows results when tested.
- Confirm the host mixer follows local volume-button changes. Hold each volume button and check the first 1 dB step, the 400 ms delay, and the 100 ms repeat interval. Check that release stops repeats and that holding both buttons stops adjustments until a new press. Check the right-to-left pink, mint, and sky-blue sweep at first configuration and USB resume, the lavender Volume intro (50%, 20%, then 80%), the cyan VU intro, and Mode presses that interrupt the sweep or an intro. Check the volume bar's green-to-red transition at 70% and the temporary volume display in VU mode. Verify that either PCM channel drives the meter and that host mute flashes the stored volume in green in both modes. Close the sink with mute on and off and confirm the two-minute white volume blink. Verify that each runtime button performs its action and keeps the display awake for 5 seconds, including after the blink times out. Reopen the sink with and without a mode change while closed and check that the last selected live mode appears. During suspend, check that the LEDs stay off and runtime buttons are ignored, including a button held through resume. Confirm that resuming with the sink closed starts a fresh white blink window. Scope the inverted waveform and first-pixel timing while streaming. Include the 200 µs latch interval before another frame, including a blackout.
- On a dummy load, verify amp enable and disable, output DC offset, pop levels, and the safe output limit at supported impedances. Exercise start, stop, plug removal, quick reconnect, VBUS dips, rate changes, suspend/resume, and resets.
- While streaming with LED updates, inject a SAI eDMA channel 15 error and verify the amp request drops, the LEDs continue updating, and playback requalifies and resumes. Inject an LED eDMA channel 0 error during a frame and verify the SAI stream continues, the RGB line returns to idle, and the latest frame is retried after the refresh interval. Record both tests and the associated fault counters.
- Verify 115200 baud UART logs on TP6 with CDC off and on, including boot and a fault. With CDC on, check console enumeration at both USB speeds, exercise every command, and confirm idle DAC commands leave the rails off. Test 384 kHz playback while running `dac dump`, sending oversized commands, and leaving the CDC reader stalled. Repeat after port close and reopen, USB reset, and suspend/resume. Verify an injected diagnostic I²C failure drops the amp, and `reboot` shuts the rails down and honors the off guard even with an unread USB reply.
- Send commands on TP7 with CDC off and on. During 384 kHz playback, run `dac dump`, saturate UART RX, and inject a framing error. Confirm that a damaged line is discarded and the next command boundary restores input. With both ports open, interleave partial commands and check that replies return to the originating port. Verify safe shutdown on UART `reboot`.
- Establish the supervisor's VBUS trip range from the fitted divider, its resistor tolerances, and the fitted TPS3808's SENSE threshold limits. The nominal divider relation is `Vtrip = VIT × (1 + Rtop/Rbottom)`. Sweep dips in amplitude and duration through that range, including dips short enough to recover before the next foreground sample while USB remains connected. [TPS3808 thresholds and timing](https://www.ti.com/lit/ds/symlink/tps3808.pdf#page=7)
- Scope VBUS, supervisor `RESET`, and `HP_AMP_REQ` at `MR`. For the amp-off bench image, isolate the amp enable downstream of the supervisor and set `HP_AMP_REQ` high via SWD before running the dip test. Confirm `OTGSC.AVVIS` events in USB device mode using `mizunagi::counters.vbus_edges`, including after USB reset and resume. Each supervisor-tripping dip must drive `MR` low before the earliest `RESET` release. With `CT` open, the release delay after SENSE recovers is 12–28 ms. Record the trip and response times. If any qualifying dip is missed, keep headphone output disabled and add board-level supervisor feedback before enabling it. [RT1011 OTG status register](https://docs.rs/imxrt-ral/latest/src/imxrt_ral/blocks/imxrt1011/usb.rs.html#1492) · [TPS3808 recovery timing](https://www.ti.com/lit/ds/symlink/tps3808.pdf#page=7)
- Measure unconfigured, configured, and suspended VBUS draw. Include the brightest frames from the intros, steady displays, and the white volume blink with the sink closed, as well as LED idle current and the amp and dummy load. Verify the 2.5 mA USB bus suspend limit within 10 ms of bus inactivity. The bench image uses the normal 120 ms bias ramp during suspend shutdown, with immediate amp disable. This timing and the always-on load require measurement and may require a board change before distribution.
- Compare baseline and fully loaded EQ playback at 44.1 and 384 kHz. Run the 30-minute high-rate soaks with both meter streams, rapid EQ edits, and diagnostics. Read diagnostic page 2 for stack margin and peak cycles, page 1 for USB and audio errors, and EQ state for analysis drops. At 384 kHz a 384-frame DMA refill has about 400,000 cycles including preemption. Check sustained 60 Hz meter delivery, suspend and disconnect, hardware fault response during settings writes, power-cut recovery, and settings retention across updates. Measure the save gap from first attenuation through full recovery on I²S and analog output against the 10 ms target.
