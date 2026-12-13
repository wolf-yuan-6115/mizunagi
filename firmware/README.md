# Mizunagi firmware

Mizunagi is a USB Audio Class 2 stereo playback device. The v1 bench build advertises 32 valid bits in four-byte subslots at 44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz over high-speed USB. Full speed exposes an idle configuration. The board pinout, power sequence, and recovery details are in [AGENTS.md](AGENTS.md).

## Build

Install Arm GNU Toolchain 14.2.Rel1, CMake 3.25 or newer, Ninja, Just, West, and Python 3. Use a native C++20 compiler for the host tests. Put the Arm tools on PATH or point `ARM_GNU_ROOT` at the toolchain directory that contains `bin/`.

```sh
just bootstrap
just test
just build
```

`just bootstrap` uses `west.yml` to fetch the SDK repositories into `.deps/sdk`. The `mcuxsdk-manifests` revision selects the NXP release, and the import list selects which components to fetch. To try the latest SDK snapshot locally, set that revision to `main` and rerun `just bootstrap`. To override a component revision, define a project with the same name, its checkout path, URL, and desired revision in `west.yml`.

The build produces `build/firmware/mizunagi.elf`, `mizunagi.map`, and `mizunagi.bin`. Every link checks the binary's FCB, IVT, and reset vectors. Use `just build --fresh` when switching compilers.

Plain `just build` with a fresh CMake cache produces the private bench image. It advertises all eight rates through 384 kHz with the headphone amp held off. The bus-powered descriptor requests 500 mA for the initial bench configuration. The DAC starts at −60 dB or the current volume if that is quieter. The measured volume limit applies throughout startup. [Shared private test VID/PID](https://pid.codes/1209/0001/)

| CMake option | Purpose |
| --- | --- |
| `MIZUNAGI_FLASH_QUAD` | Use quad-output reads on the GD25Q16CEIGR at 30 MHz by default. Set `OFF` for single-lane board bring-up or recovery. |
| `MIZUNAGI_RATE_MASK` | Hex bit mask in the rate order above. Default `0xff`. Use `0x02` for 48 kHz-only bring-up. |
| `MIZUNAGI_USB_VID` and `MIZUNAGI_USB_PID` | Authorized four-digit hexadecimal USB IDs. |
| `MIZUNAGI_AMP_ENABLED` | Enable headphone output with a measured jack polarity and `MIZUNAGI_VBUS_RECOVERY_QUALIFIED=ON`. Defaults to `OFF`. |
| `MIZUNAGI_VBUS_RECOVERY_QUALIFIED` | Set to `ON` after the assembled board passes the VBUS and amp recovery checks below. |
| `MIZUNAGI_JACK_INSERTED` | Measured `LOW` or `HIGH` level for the inserted jack. |
| `MIZUNAGI_MAX_VOLUME_CODE` | Loudest permitted DAC attenuation code. The default `120` is −60 dB. |
| `MIZUNAGI_USB_POWER_MA` | Measured maximum configured VBUS current in mA, rounded up in the descriptor. |

Distributable images require `-DMIZUNAGI_RELEASE=ON`, an authorized VID/PID, the qualified headphone amp path, all eight rates enabled, and `-DMIZUNAGI_BOARD_QUALIFIED=ON` after the measurements below pass. Pass build options after `just build`. Use `just build --fresh` to restore the private bench defaults after a custom configuration.

## Flash via ROM USB

Install NXP's [SPSDK host tools](https://spsdk.readthedocs.io/en/stable/apps/sdphost.html) and obtain the RT1010 `ivt_flashloader.bin` described in [NXP AN12238](https://www.nxp.com/docs/en/nxp/application-notes/AN12238.pdf#page=20). Enter ROM download mode using Boot and Reset as described in the board reference. Run this command with the target board attached.

```sh
just flash /path/to/ivt_flashloader.bin
```

The recipe loads the flashloader into RAM. For a quad image it checks the flash JEDEC ID, sets the nonvolatile quad-enable bit if needed, and verifies both status bytes while preserving their protection bits. It then uses the image's FlexSPI Configuration Block (FCB) to erase the 4 KiB sectors covered by the image, program external NOR, and compare the readback. Reset in normal boot mode after verification. [GD25Q16C datasheet](https://cdn.sparkfun.com/assets/learn_tutorials/1/7/9/1/gd25q16c_v3_2_20210513-1668164.pdf#page=17)

For initial board bring-up, use `just build -DMIZUNAGI_FLASH_QUAD=OFF` to test single-lane boot and recovery. If you program a quad image over SWD, ensure the flash already has the quad-enable bit set before booting it. The ROM USB recipe handles that step automatically.

## Hardware qualification pending

- Confirm ROM recovery and cold XIP boot in single-lane mode. With QE initially clear, flash a quad image over ROM USB, verify the readback, then power-cycle the board and confirm QE persists and cold boot uses all four flash data lines.
- Check the oscillator enable polarity, rail and reset guards, DPLL lock, and jack switch with the amp disabled. Scope I²S with known left/right samples that exercise the low-order bits. At 352.8 and 384 kHz, verify BCLK duty cycle and at least 4.1 ns setup and 2 ns hold at the DAC's rising BCLK edge. [ES9018K2M audio timing](https://www.esstech.com/wp-content/uploads/2024/09/ES9018K2M-Datasheet-v3.7.pdf#page=30)
- On Linux, confirm `480M` in `lsusb -t`. Use ALSA hardware playback (`hw:`) with `S32_LE` and two channels at all eight rates. Soak at 352.8 and 384 kHz for 30 minutes each. Use USB captures to check feedback, packet size, and uninterrupted playback while changing volume and LEDs. Inspect `mizunagi::counters` over SWD for USB transfer errors, malformed packets, ring overruns, underrun blocks, stream faults, VBUS latch events, and LED DMA errors. Record macOS and Windows results when tested.
- Confirm the host mixer follows local volume-button changes. Check the right-to-left boot sweep, both Mode button intros, the Volume bar's red transition at 70%, and the temporary volume display in VU mode. Verify that either PCM channel drives the meter, and that mute and suspend darken the display. Scope the inverted waveform and first-pixel timing while streaming. Include the 200 µs latch interval before another frame, including a blackout. Qualify headphone volume on a dummy load, including DC offset, pops, output level, plug removal, VBUS dips, rate changes, and resets.
- While streaming with LED updates, inject a SAI eDMA channel 15 error and verify the amp request drops, the LEDs continue updating, and playback requalifies and resumes. Inject an LED eDMA channel 0 error during a frame and verify the SAI stream continues, the RGB line returns to idle, and the latest frame is retried after the refresh interval. Record both tests and the associated fault counters.
- Establish the supervisor's VBUS trip range from the fitted divider, its resistor tolerances, and the fitted TPS3808's SENSE threshold limits. The nominal divider relation is `Vtrip = VIT × (1 + Rtop/Rbottom)`. Sweep dips in amplitude and duration through that range, including dips short enough to recover before the next foreground sample while USB remains connected. [TPS3808 thresholds and timing](https://www.ti.com/lit/ds/symlink/tps3808.pdf#page=7)
- Scope VBUS, supervisor `RESET`, and `HP_AMP_REQ` at `MR`. For the amp-off bench image, isolate the amp enable downstream of the supervisor and set `HP_AMP_REQ` high via SWD before running the dip test. Confirm `OTGSC.AVVIS` events in USB device mode using `mizunagi::counters.vbus_edges`, including after USB reset and resume. Each supervisor-tripping dip must drive `MR` low before the earliest `RESET` release. With `CT` open, the release delay after SENSE recovers is 12–28 ms. Record the trip and response times. If any qualifying dip is missed, keep headphone output disabled and add board-level supervisor feedback before enabling it. [RT1011 OTG status register](https://docs.rs/imxrt-ral/latest/src/imxrt_ral/blocks/imxrt1011/usb.rs.html#1492) · [TPS3808 recovery timing](https://www.ti.com/lit/ds/symlink/tps3808.pdf#page=7)
- Measure unconfigured, configured, and suspended VBUS draw. Include the full-length white intro frame, LED idle current, and the amp and dummy load. Verify the 2.5 mA suspend limit within 10 ms of bus inactivity. The bench image uses the normal 120 ms bias ramp during suspend shutdown, with immediate amp disable. This timing and the always-on load require measurement and may require a board change before distribution.
