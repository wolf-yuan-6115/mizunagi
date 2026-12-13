# Mizunagi

Mizunagi is a stereo headphone DAC that receives audio and power over USB-C. Its high-speed USB Audio Class 2 (UAC2) firmware advertises 32-bit stereo PCM at eight sample rates from 44.1 to 384 kHz.

The board uses an NXP MIMXRT1011 microcontroller, an ESS ES9018K2M DAC, and an OPA1622 headphone amplifier. The volume buttons adjust playback level, and the Mode button switches the ten RGB LEDs between a volume bar and a VU meter.

## [`board/`](board/)

![3D render of the Mizunagi PCB](assets/mizunagi-pcb-render.jpg)

See the [board README](board/README.md) for the KiCad project, circuit notes, and JLCPCB files.

## [`case/`](case/)

![3D render of the assembled Mizunagi case](assets/mizunagi-case-render.jpg)

STEP models cover the two case halves, the button caps, and the light guide for the RGB LEDs. See the [case README](case/README.md) for the model links.

## [`firmware/`](firmware/)

The firmware uses C++20 and the NXP MCUXpresso SDK. It handles audio streaming, DAC control, button input, and the LED display.

Install the tools listed in the [firmware README](firmware/README.md). Run the following commands from the repository root to fetch the SDK, run the host tests, and build the firmware.

```sh
cd firmware
just bootstrap
just test
just build
```

The build writes the firmware image to `firmware/build/firmware/mizunagi.bin`. To program the board, follow the [ROM USB flashing instructions](firmware/README.md#flash-via-rom-usb).
