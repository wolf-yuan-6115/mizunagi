# Mizunagi

![Render of Mizunagi on a desk with a headphone cable plugged in](assets/mizunagi-table-render.jpg)

Mizunagi is a compact USB-C headphone DAC for your desk. One USB-C cable carries audio and power from your computer. Plug in your favorite wired headphones and adjust the volume with the buttons on Mizunagi.

The LED bar responds to the music by default. Adjust the volume to see its level briefly, or press Mode to keep the volume bar on during playback.

The name **Mizunagi (水凪)** combines the Japanese words *mizu* (水), meaning water, and *nagi* (凪), the calm that sets in when the wind dies down. The ripple pattern across the case echoes that image.

Inside, an **ESS ES9018K2M** DAC feeds a pair of **TI OPA1612** op-amps in the I/V stage. A **TI OPA1622** amplifier drives the headphone output.

The bench firmware advertises **16-bit, packed 24-bit, and 32-bit stereo PCM** over high-speed USB Audio Class 2 at **44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz**.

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

## [`app/`](app/)

![The Mizunagi app with the device, its live spectrum and the EQ and status tiles](assets/mizunagi-app.jpg)

A web app that shows the device in 3D with its LED meter and live spectrum, edits the EQ and shows diagnostics over WebHID. It needs Chrome or Edge. See the [app README](app/README.md) to run it.

## Licenses

Copyright © 2026 Wolf Yuan (me at wolf-yuan.dev)

| Component | License |
| --- | --- |
| Hardware designs in [`board/`](board/) and [`case/`](case/) | [CERN Open Hardware Licence v2 – Strongly Reciprocal](LICENSE-HARDWARE) (`CERN-OHL-S-2.0`) |
| Software in [`firmware/`](firmware/) and [`app/`](app/) | [GNU Affero General Public License v3 or later](LICENSE-SOFTWARE) (`AGPL-3.0-or-later`) |

The [Mizunagi repository](https://gitlab.com/wolf-yuan/mizunagi) contains the design files and source code. The designs and resulting hardware come without any express or implied warranty, including merchantability, satisfactory quality, or fitness for a particular purpose.

Third-party components and dependencies retain their own licenses.
