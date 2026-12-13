# Mizunagi firmware

Mizunagi is a USB Audio Class 2 stereo headphone DAC. The private bench build advertises 32-bit stereo PCM at 44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz over high-speed USB. At full speed the device enumerates in an idle configuration.

The default build keeps the headphone amp off. Hardware qualification is pending.

The volume buttons adjust playback volume. The Mode button switches the LEDs between a volume bar and a VU meter.

## Build and test

Install Arm GNU Toolchain 14.2.Rel1, CMake 3.25 or newer, Ninja, Just, West, Python 3, and a native C++20 compiler for host tests. Add the Arm tools to `PATH` or set `ARM_GNU_ROOT` to the toolchain directory containing `bin/`.

```sh
just bootstrap
just test
just build
```

The firmware image is `build/firmware/mizunagi.bin`. The ELF and map file are in the same directory.

## Flash via ROM USB

Install NXP SPSDK and obtain the RT1010 `ivt_flashloader.bin`. [SPSDK tools](https://spsdk.readthedocs.io/en/stable/apps/sdphost.html) · [NXP flashloader instructions](https://www.nxp.com/docs/en/nxp/application-notes/AN12238.pdf#page=20)

With the board connected, hold Boot, press and release Reset, and keep Boot held until reset releases.

```sh
just flash /path/to/ivt_flashloader.bin
```

After verification, reset the board with Boot released.

See `AGENTS.md` for [build options](AGENTS.md#build-configuration), the [board reference](AGENTS.md#board-requirements), and the [hardware qualification checklist](AGENTS.md#hardware-qualification-pending).
