/*
 * Mizunagi firmware and web app for the USB-C headphone DAC
 * Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

import { expect, it } from 'vitest'
import { blink, LedBar, meterPercent, volumePercent } from './leds'
import type { Playback } from './protocol'

const playing: Playback = { rate: 48000, highSpeed: true, streaming: true, plugged: true, muted: false, attenuation: 40 }
const lit = (leds: ReturnType<LedBar['update']>) => leds.filter((led) => led.some((channel) => channel > 0)).length

it('uses the cubic scale from the firmware', () => {
  // firmware/README.md: a peak at one-eighth of full scale lights five LEDs, and -60 dB is 10% volume.
  expect(meterPercent(20 * Math.log10(1 / 8))).toBe(50)
  expect(meterPercent(-120)).toBe(0)
  expect(meterPercent(0)).toBe(100)
  expect(volumePercent(120)).toBe(10)
  expect(volumePercent(0)).toBe(100)
})

it('matches the Aurora palette', () => {
  const bar = new LedBar()
  const leds = bar.update(0, playing, 0)
  const jade = [0, 51, 22]
  const blue = [0, 13, 51]
  const pink = [51, 0, 26]
  expect(leds.map((led) => led.map((channel) => Math.round(channel * 51)))).toEqual([
    jade, jade, jade, jade, jade, blue, blue, blue, pink, pink,
  ])
})

it('smooths the live level with a faster rise than fall and resets on mute', () => {
  const bar = new LedBar()
  bar.update(0, playing, -120)
  expect(lit(bar.update(34, playing, 0))).toBe(9)
  expect(lit(bar.update(170, playing, 0))).toBe(10)
  expect(lit(bar.update(204, playing, -120))).toBe(5)
  expect(lit(bar.update(400, playing, -120))).toBe(0)
  bar.update(600, playing, 0)
  expect(lit(bar.update(601, { ...playing, muted: true }, 0))).toBe(0)
  expect(lit(bar.update(602, playing, -120))).toBe(0)
})

it('shows the volume for 1.5 seconds after it changes', () => {
  const bar = new LedBar()
  expect(lit(bar.update(0, playing, -120))).toBe(0)
  const quieter = { ...playing, attenuation: 120 }
  expect(lit(bar.update(100, quieter, 0))).toBe(1)
  expect(lit(bar.update(1500, quieter, 0))).toBe(1)
  expect(lit(bar.update(1800, quieter, 0))).toBe(10)
})

it('blinks while muted or idle and goes dark without a device', () => {
  const bar = new LedBar()
  bar.update(0, { ...playing, muted: true }, 0)
  expect(bar.update(400, { ...playing, muted: true }, 0)[0]).toEqual([0, 1, 0])
  expect(lit(bar.update(1200, { ...playing, muted: true }, 0))).toBe(0)
  bar.update(2000, { ...playing, streaming: false }, 0)
  expect(bar.update(2400, { ...playing, streaming: false }, 0)[0]).toEqual([1, 1, 1])
  expect(lit(bar.update(2000 + 120_400, { ...playing, streaming: false }, 0))).toBe(0)
  expect(lit(bar.update(3000, null, 0))).toBe(0)
  expect(blink(100)).toBe(0.5)
})
