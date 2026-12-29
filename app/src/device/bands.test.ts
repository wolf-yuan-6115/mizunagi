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
import { detentGain, isUsed, openHz } from './bands'
import { FLAT_BAND } from './protocol'

it('treats a band with kept settings as used even when it is off', () => {
  expect(isUsed(FLAT_BAND)).toBe(false)
  expect(isUsed({ ...FLAT_BAND, enabled: true })).toBe(true)
  expect(isUsed({ ...FLAT_BAND, gain: 3 })).toBe(true)
})

it('spreads new bands so none lands on another', () => {
  const bands = Array.from({ length: 10 }, () => FLAT_BAND)
  for (let i = 0; i < 10; i++) bands[i] = { ...FLAT_BAND, enabled: true, hz: openHz(bands) }
  expect(new Set(bands.map((band) => band.hz)).size).toBe(10)
  expect(bands.every((band) => isUsed({ ...band, enabled: false }))).toBe(true)
})

it('catches a drag at zero gain', () => {
  expect(detentGain(0.3)).toBe(0)
  expect(detentGain(-0.3)).toBe(0)
  expect(detentGain(0.44)).toBe(0.4)
  expect(detentGain(-5.26)).toBe(-5.3)
})
