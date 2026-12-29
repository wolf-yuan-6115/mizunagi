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

# Mizunagi app development

The app uses React, Vite and TypeScript, with three.js through React Three Fiber. Use pnpm. It talks to the device over WebHID and has no server.

## License headers

Start each new project file in `app/` that supports comments with the AGPL notice at the top of [LICENSE-SOFTWARE](../LICENSE-SOFTWARE). Use the file's comment syntax, keep any required shebang first, and preserve existing copyright notices and the `AGPL-3.0-or-later` identifier. Include tests, tools, templates, configuration, and documentation. Leave generated files and third-party dependencies alone.

## Commits

Use a single Conventional Commit subject such as `feat: add USB audio feedback`. Leave the commit body empty. Do not add `Co-Authored-By` lines or any other mention of an AI agent. Commit each coherent, independently verified milestone on `main` as soon as its checks pass. Check the staged paths before committing. Keep `node_modules/` and `dist/` out of the repository. Record board checks as pending until measured on an assembled board.

## Commands

| Command | Purpose |
| --- | --- |
| `pnpm dev` | Start the development server. Add `?fake` to the address for a simulated board. |
| `pnpm check` | Run the linter, tests, type checker and production build. Run it before each commit. |
| `pnpm model` | Rebuild `src/scene/mizunagi.glb` from `case/Mizunagi_Case_Assembly.step`. Needs `uv`. Run it after the case changes. |
| `pnpm model:board <export.glb>` | Rebuild `src/scene/board.glb` from a KiCad GLB export of `board/mizunagi.kicad_pcb` with silkscreen and solder mask, but without copper. Use the absolute path of the export. Run it after the board changes, and check the rectangles in `src/scene/Parts.tsx`. |

## Layout

| Path | Contents |
| --- | --- |
| `src/device/protocol.ts` | Report layouts, limits and the meter decoder. Pure functions. |
| `src/device/device.ts` | The `Mizunagi` class. Owns the connection, request queue, polling, meter session and EQ edits. |
| `src/device/bands.ts` | Rules for free bands, the start frequency of a new band and the zero gain detent. |
| `src/device/apo.ts` | Reads and writes Equalizer APO filter text. Follows the Equalizer APO source, including corner frequencies of `LS` and `HS`. Shelves convert between Q and the slope that the device takes. |
| `src/device/eq.ts` | Port of the firmware's filter response. |
| `src/device/leds.ts` | Reads the LED frame from the VU report. Estimates it for older firmware that does not send one. |
| `src/device/fake.ts` | Simulated board for the tests and `?fake`. |
| `src/scene/` | The 3D scene. Units are mm and match the case. CAD X, Y, Z map to scene X, −Z, Y. |
| `src/scene/Pucks.tsx`, `water.ts` | The EQ pucks and their tray, and the ripples on the curve. |
| `src/scene/Parts.tsx` | Places the outlines and lines that join the status values to their parts on the board. |
| `src/scene/keys.ts` | The tiles in front of the case. Each one opens a view. |
| `src/ui/` | The EQ and status panels. |

## Device protocol

The firmware is the reference. Read `firmware/src/usb/protocol.hpp`, `control.cpp`, `streams.cpp` and `capabilities.cpp`, and `firmware/src/audio/equalizer.cpp` before changing `src/device/`. When the firmware protocol changes, update `protocol.ts` and `fake.ts` together.

- Commands use Feature report `0x10`. `sendFeatureReport` takes 63 bytes without the report ID. In Chromium, `receiveFeatureReport` returns 64 bytes with it. Input reports arrive as 63 bytes without it.
- The device holds one Feature reply. Send every request through the queue in `Mizunagi`, and match replies by request ID.
- A repeated request with the same ID and content returns the cached reply and does not run again. The app polls pending replies this way. Use a new ID for each new action.
- Each EQ write carries the settings version and returns the new one. On `STALE`, read the version again. On `BUSY`, wait for the filter fade to finish and retry.
- Meters need a ping every 500 ms and stop after 1,500 ms without one. Subscribe again after `EXPIRED`. Release them while the page is hidden.
- The VU report carries the LED frame in every LED state, also while its levels are invalid. Flag bit 3 marks it. Draw it as it is, and do not add LED effects to the app.
- Both parts of a spectrum frame must match in source, owner, sequence and timestamp. Never draw half a frame.
- Diagnostic page 0 ends with the USB bit depth, which is 0 while no stream is open. Older firmware leaves it out and only takes 32-bit samples.
- Read diagnostic pages 1 to 5 only while the status view is open. A failed DAC read stops playback in the firmware, so do not poll pages 4 and 5. Read them until they answer once per playback session.
- Never send Feature report `0x01`. It reboots the board or enters the ROM downloader.
- Volume, mute, sample rate and LED mode cannot be set over HID. Do not add controls for them until the firmware supports it.
- Never save a profile without a user action.

## Interface

- Set all text in Space Mono, including labels in the 3D scene.
- Take colors from the tokens in `src/app.css`. Blue marks what the user can edit. The LED colors come from the firmware and belong to the LED bar.
- The camera moves between fixed views in `src/scene/Framing.tsx`. The user cannot orbit or drag the model.
- The overview shows only the device, spectrum and readouts. Open each feature from its own small tile on the desk in front of the case (`src/scene/Key.tsx`), with its own view and a matching button for the keyboard.
- Each of the ten filters is a puck. Free pucks wait in the tray. A puck on the graph shapes the sound, and a puck on its dark side is a band that is off. Use the same light puck, dark side and groove in the panel. The puck under the pointer, or else the selected one, shows the response of its band alone as a deeper blue area.
- Keep controls thin and flat. A light tile in a dark groove is the chosen one.
- Motion comes from the water: a ring when a puck lands and a larger one when a save succeeds. Do not delay input for it, and let the curve settle on the real response within a second.
- The lid light in `src/scene/Case.tsx` is matched to a photo of the device. The LEDs blend into one strip, and the light fades through the resin and shows on the crests of the ripples. LED values are linear light, and a dimmed bar keeps its shape and gets darker. Do not copy the white core that cameras show, as that is overexposure.
- Keep EQ curves, scales, pucks and controls in the EQ view, which looks straight down so the graph is flat.
- Let the scene show state. The USB cable appears when the device is connected, and the headphone plug when the jack reports one. Do not add text that explains the interface.
- Show only values read from the device.
- The status view fades the lid and shows the real board. Each value belongs to the part that it describes, with a line from its title to that part. Narrow screens name the parts on the board and list the values below it.
- The status view shows values and has no controls. A count that rises while it is open shows the increase in the warning color.
- Prefer native elements such as `<dialog>`, `popover` and range inputs over new dependencies.
- Give every puck and tile in the scene an equivalent control in the panel, so that the keyboard reaches it.
- Keep meter data out of React state. Read `mizunagi.live` in `useFrame`.
- Respect `prefers-reduced-motion`.

## Hardware checks passed

Reported on the tested device on 2026-12-29:

- Playback at 384 kHz with EQ enabled.
- EQ adjustments during playback.
- WebHID connection, reconnection and unplugging.

## Hardware checks pending

- Record device chooser, automatic reconnection and unplugging results for Chrome and Edge on Linux, macOS and Windows. The initial pass did not specify the browser or OS.
- Compare the LED bar in the app with the device in both LED modes during playback, on volume and mode changes, while muted, with the sink closed and after it dims.
- Confirm that the device retains the final band value after dragging.
- Save a profile and a power-on profile, power-cycle the device and confirm both.
- Play 16, 24 and 32-bit streams at the same sample rate and confirm that the bit depth in the app follows. Check that it shows 32-bit on firmware without the field.
- Open the status view during playback at each sample rate. Confirm that audio has no dropouts, and compare the values with the `temp` and other diagnostic commands on the console.
- Run the meters for 30 minutes at 384 kHz while editing. Check the drop counters in the EQ state.
