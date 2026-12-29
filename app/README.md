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

# Mizunagi app

A web app for Mizunagi. It shows the device in 3D with its LED meter and live spectrum. Press a tile in front of the device to edit the filters or see its status over WebHID.

## Use the EQ

The device has ten filters, and each one is a puck. The panel has the same controls for the keyboard.

| Action | Result |
| --- | --- |
| Drag a puck from the tray to the graph | Adds a band |
| Drag a puck on the graph | Sets frequency and gain |
| Scroll over a puck | Sets Q or slope |
| Double-click a puck | Turns the band off or on |
| Drag a puck off the graph | Removes the band |
| Double-click the graph | Adds a band there |

## Check the status

The Status tile opens the case and shows values next to the parts of the board that they come from: the audio buffer, the sample rate that the DAC measures, error counts, the MCU temperature and more. Counts start at power-on. A number such as `+3` is the increase since you opened the view.

## Run it

Install Node.js 26 and pnpm, then run the following from `app/`.

```sh
pnpm install
pnpm dev
```

Open the printed address in Chrome or Edge on a computer and select **Connect**. Add `?fake` to the address to use a simulated board. The simulated board is only in development builds.

On Linux, grant your user access to the board with the [udev rule](../firmware/README.md#flash-via-rom-usb). Without the rule the browser lists Mizunagi but cannot open it.

`pnpm build` writes a static site to `dist/`. Serve it over HTTPS or from `localhost`, as WebHID requires.

## Equalizer APO files

Open the menu next to the profiles to import or export the current profile as Equalizer APO text, the format that AutoEq and Room EQ Wizard write. Paste the text, or open or drop a file. An import is not saved until you select **Save**.

- The device takes 10 filters, ±12 dB per filter, a Q up to 10 and shelves up to 12 dB per octave. The import dialog lists each line that it had to limit or skip.
- `BP`, `AP`, `GraphicEQ`, `Convolution`, `Delay`, `Copy`, `Include` and custom coefficients are not supported.
- Without a `Preamp` line the preamp stays automatic. An export writes the preamp that the device applies.

## Limits

- Volume and mute are read-only. The firmware takes them from USB audio controls and the buttons on the device.
- The LED bar mirrors the device. Older firmware does not report its LEDs, so the app then estimates them and always shows the VU meter.
- One client at a time can receive meters. A second tab can still edit the EQ.

See [AGENTS.md](AGENTS.md) for development.
