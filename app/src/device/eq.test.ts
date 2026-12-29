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
import { axisToHz, bandResponse, hzToAxis, response } from './eq'
import { type Band, FLAT_BAND } from './protocol'

const band = (patch: Partial<Band>): Band => ({ ...FLAT_BAND, enabled: true, ...patch })

it('reaches the set gain where each filter defines it', () => {
  for (const rate of [44100, 384000]) {
    expect(bandResponse(band({ gain: 6, q: 10, hz: 20 }), 20, rate)).toBeCloseTo(6, 3)
    expect(bandResponse(band({ type: 'lowShelf', gain: -9, hz: 1000 }), 1, rate)).toBeCloseTo(-9, 2)
    expect(bandResponse(band({ type: 'highShelf', gain: 9, hz: 200 }), 20000, rate)).toBeCloseTo(9, 1)
    expect(bandResponse(band({ type: 'lowPass', q: Math.SQRT1_2 }), 1000, rate)).toBeCloseTo(-3.01, 1)
    expect(bandResponse(band({ type: 'highPass', q: Math.SQRT1_2 }), 1000, rate)).toBeCloseTo(-3.01, 1)
    expect(bandResponse(band({ type: 'notch' }), 1000, rate)).toBeLessThan(-60)
  }
})

it('sums enabled bands only', () => {
  const bands = [band({ gain: 3 }), band({ gain: 4 }), band({ gain: 5, enabled: false })]
  expect(response(bands, 1000, 48000)).toBeCloseTo(7)
})

it('maps frequencies to the log axis and back', () => {
  expect(hzToAxis(20)).toBe(0)
  expect(hzToAxis(20000)).toBe(1)
  expect(axisToHz(hzToAxis(440))).toBeCloseTo(440)
})
