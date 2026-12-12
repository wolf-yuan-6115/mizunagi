# Mizunagi firmware

Mizunagi is a USB Audio Class 2 stereo playback device. The v1 bench build advertises 32 valid bits in four-byte subslots at 44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz over high-speed USB. Full speed exposes an idle configuration. The board pinout, power sequence, and recovery details are in [AGENTS.md](AGENTS.md).

## Build

Install Arm GNU Toolchain 14.2.Rel1, CMake 3.25 or newer, Ninja, Just, West, and Python 3. Use a native C++20 compiler for the host tests. Put the Arm tools on PATH or point `ARM_GNU_ROOT` at the toolchain directory that contains `bin/`.

```sh
just bootstrap
just test
just build
```

West fetches the pinned MCUXpresso SDK 26.09.00 into `.deps/sdk`. The build produces `build/firmware/mizunagi.elf`, `mizunagi.map`, and `mizunagi.bin`. Every link checks the binary's FCB, IVT, and reset vectors. Use `just build --fresh` when switching compilers.

The default image uses the [shared private test VID/PID](https://pid.codes/1209/0001/). It permits USB-to-I²S bring-up with the headphone amp held off. The bus-powered descriptor requests 500 mA for the initial bench configuration. The DAC starts at −60 dB or the current volume if that is quieter. The measured volume limit applies throughout startup.

| CMake option | Purpose |
| --- | --- |
| `MIZUNAGI_RATE_MASK` | Hex bit mask in the rate order above. Default `0xff`. Use `0x02` for 48 kHz-only bring-up. |
| `MIZUNAGI_USB_VID` and `MIZUNAGI_USB_PID` | Authorized four-digit hexadecimal USB IDs. |
| `MIZUNAGI_AMP_ENABLED` | Enable the headphone amp path after confirming the jack and clock behavior. |
| `MIZUNAGI_JACK_INSERTED` | Measured `LOW` or `HIGH` level for the inserted jack. |
| `MIZUNAGI_MAX_VOLUME_CODE` | Loudest permitted DAC attenuation code. The default `120` is −60 dB. |
| `MIZUNAGI_USB_POWER_MA` | Measured maximum configured VBUS current in mA, rounded up in the descriptor. |

Distributable images require `-DMIZUNAGI_RELEASE=ON`, an authorized VID/PID, all eight rates enabled, and `-DMIZUNAGI_BOARD_QUALIFIED=ON` after the measurements below pass. Pass build options after `just build`.

## Flash via ROM USB

Install NXP's [SPSDK host tools](https://spsdk.readthedocs.io/en/stable/apps/sdphost.html) and obtain the RT1010 `ivt_flashloader.bin` described in [NXP AN12238](https://www.nxp.com/docs/en/nxp/application-notes/AN12238.pdf#page=20). Enter ROM download mode using Boot and Reset as described in the board reference. Run this command with the target board attached.

```sh
just flash /path/to/ivt_flashloader.bin
```

The recipe loads the flashloader into RAM, configures it with the image's single-pad FCB, erases the 4 KiB sectors covered by the image, programs external NOR, and compares the readback. Reset in normal boot mode after verification.

## Hardware qualification pending

- Confirm ROM recovery and cold XIP boot. Check the oscillator enable polarity, rail and reset guards, DPLL lock, and jack switch with the amp disabled. Scope I²S with known left/right samples that exercise the low-order bits. At 352.8 and 384 kHz verify BCLK duty cycle and meet 4.1 ns setup and 2 ns hold at the DAC.
- On Linux, confirm `480M` in `lsusb -t`. Use ALSA hardware playback (`hw:`) with `S32_LE` and two channels at all eight rates. Soak at 352.8 and 384 kHz for 30 minutes each. Use USB captures to check feedback, packet size, and uninterrupted playback while changing volume and LEDs. The SWD symbol `mizunagi::counters` contains USB transfer errors, malformed packets, ring overruns, underrun blocks, stream faults, and LED DMA errors. Record macOS and Windows results when tested.
- Confirm the host mixer follows local volume-button changes and that USB volume and mute drive the ten-pixel white bar. Verify the inverted RGB waveform and first-pixel timing while streaming. Qualify headphone volume on a dummy load, including DC offset, pops, output level, plug removal, VBUS dips, rate changes, and resets. Confirm that a short VBUS dip clears the amp request before hardware can re-enable it.
- Measure unconfigured, configured, and suspended VBUS draw. Include the white bar at full length, LED idle current, and the amp and dummy load. Verify the 2.5 mA suspend limit within 10 ms of bus inactivity. The bench image uses the normal 120 ms bias ramp during suspend shutdown, with immediate amp disable. This timing and the always-on load require measurement and may require a board change before distribution.
