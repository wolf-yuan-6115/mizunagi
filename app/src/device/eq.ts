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

import { type Band, MAX_HZ, MIN_HZ } from './protocol'

const OCTAVES = Math.log(MAX_HZ / MIN_HZ)

/** Position of a frequency on the 20 Hz to 20 kHz log axis, 0 to 1. */
export const hzToAxis = (hz: number) => Math.log(hz / MIN_HZ) / OCTAVES
export const axisToHz = (x: number) => MIN_HZ * Math.exp(x * OCTAVES)

/** Gain of one band in dB. Same prewarped prototype as firmware/src/audio/equalizer.cpp. */
export function bandResponse(band: Band, hz: number, rate: number): number {
  let g = Math.tan((Math.PI * band.hz) / rate)
  const A = 10 ** (band.gain / 40)
  let k = 1 / band.q
  let lo = 1
  let hi = 1
  let mid = 0
  switch (band.type) {
    case 'peak':
      k /= A
      mid = k * A * A
      break
    case 'lowShelf':
      k = Math.sqrt((A + 1 / A) * (k - 1) + 2)
      mid = k * A
      g /= Math.sqrt(A)
      lo = A * A
      break
    case 'highShelf':
      k = Math.sqrt((A + 1 / A) * (k - 1) + 2)
      mid = k * A
      g *= Math.sqrt(A)
      hi = A * A
      break
    case 'lowPass':
      hi = 0
      break
    case 'highPass':
      lo = 0
      break
  }
  const x = Math.tan((Math.PI * Math.min(hz, rate * 0.499)) / rate) ** 2 / (g * g)
  const a = lo - hi * x
  const b = 1 - x
  const power = (a * a + mid * mid * x) / (b * b + k * k * x)
  return 10 * Math.log10(Math.max(power, 1e-12))
}

/** Combined gain of the enabled bands in dB, before the preamp. */
export function response(bands: Band[], hz: number, rate: number): number {
  return bands.reduce((sum, band) => (band.enabled ? sum + bandResponse(band, hz, rate) : sum), 0)
}
