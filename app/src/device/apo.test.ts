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

import { describe, expect, it } from 'vitest'
import { formatApo, parseApo } from './apo'
import { bandResponse } from './eq'
import { type Band, FLAT_BAND, type Profile } from './protocol'

const first = (line: string) => parseApo(line).profile.bands[0]

/** Gain in dB of a biquad from the Audio EQ Cookbook, which Equalizer APO uses. `alpha` gets A. */
function cookbook(kind: string, f0: number, gain: number, alpha: (sin: number, A: number) => number, hz: number, rate: number) {
  const w = (2 * Math.PI * f0) / rate
  const A = 10 ** (gain / 40)
  const c = Math.cos(w)
  const a = alpha(Math.sin(w), A)
  const r = 2 * Math.sqrt(A) * a
  const s = kind === 'LS' ? 1 : -1
  const [b, d] = {
    PK: [[1 + a * A, -2 * c, 1 - a * A], [1 + a / A, -2 * c, 1 - a / A]],
    LP: [[(1 - c) / 2, 1 - c, (1 - c) / 2], [1 + a, -2 * c, 1 - a]],
    HP: [[(1 + c) / 2, -1 - c, (1 + c) / 2], [1 + a, -2 * c, 1 - a]],
    NO: [[1, -2 * c, 1], [1 + a, -2 * c, 1 - a]],
  }[kind] ?? [
    [A * (A + 1 - s * (A - 1) * c + r), s * 2 * A * (A - 1 - s * (A + 1) * c), A * (A + 1 - s * (A - 1) * c - r)],
    [A + 1 + s * (A - 1) * c + r, s * -2 * (A - 1 + s * (A + 1) * c), A + 1 + s * (A - 1) * c - r],
  ]
  const power = ([x, y, z]: number[]) => {
    const p = (2 * Math.PI * hz) / rate
    return (x + y * Math.cos(p) + z * Math.cos(2 * p)) ** 2 + (y * Math.sin(p) + z * Math.sin(2 * p)) ** 2
  }
  return 10 * Math.log10(power(b) / power(d))
}
const byQ = (q: number) => (sin: number) => sin / (2 * q)
const bySlope = (s: number) => (sin: number, A: number) => (sin / 2) * Math.sqrt((A + 1 / A) * (1 / s - 1) + 2)

describe('reading', () => {
  it('sounds like Equalizer APO', () => {
    const cases: [string, string, number, number, (sin: number, A: number) => number][] = [
      ['ON PK Fc 105 Hz Gain -2.6 dB Q 0.70', 'PK', 105, -2.6, byQ(0.7)],
      ['ON LSC Fc 105 Hz Gain 5.5 dB Q 0.70', 'LS', 105, 5.5, byQ(0.7)],
      ['ON HSC Fc 8000 Hz Gain -6 dB Q 0.4272', 'HS', 8000, -6, byQ(0.4272)],
      ['ON LSC 6 dB Fc 300 Hz Gain 5.0 dB', 'LS', 300, 5, bySlope(0.5)],
      ['ON HS Fc 1000 Hz Gain -3.0 dB', 'HS', 1000, -3, bySlope(0.9)],
      // Corner frequencies: the center lies |gain| / 80 / slope decades further in.
      ['ON LS 6dB Fc 50.0 Hz Gain 7.2 dB', 'LS', 50 * 10 ** (7.2 / 80 / 0.5), 7.2, bySlope(0.5)],
      ['ON HS 12dB Fc 500 Hz Gain -5.0 dB', 'HS', 500 / 10 ** (5 / 80), -5, bySlope(1)],
      ['ON LP Fc 8000 Hz', 'LP', 8000, 0, byQ(Math.SQRT1_2)],
      ['ON HPQ Fc 20.0 Hz Q 0.500', 'HP', 20, 0, byQ(0.5)],
    ]
    for (const [line, kind, f0, gain, alpha] of cases) {
      const band = first(`Filter 1: ${line}`)
      for (const rate of [48000, 384000]) {
        for (const hz of [30, 100, 300, 1000, 3000, 10000]) {
          const wanted = cookbook(kind, f0, gain, alpha, hz, rate)
          expect(Math.abs(bandResponse(band, hz, rate) - wanted), `${line} at ${hz} Hz`).toBeLessThan(0.1)
        }
      }
    }
  })

  it('reads an AutoEq file', () => {
    const { profile, count, notes } = parseApo(
      'Preamp: -6.2 dB\r\nFilter 1: ON LSC Fc 105 Hz Gain 5.5 dB Q 0.71\r\nFilter 2: ON PK Fc 2512 Hz Gain -3.1 dB Q 1.42\r\n',
    )
    expect(profile.preamp).toBe(-6.2)
    expect(profile.bands).toHaveLength(10)
    expect(profile.bands[1]).toEqual({ type: 'peak', enabled: true, hz: 2512, q: 1.42, gain: -3.1 })
    expect({ count, notes }).toEqual({ count: 2, notes: [] })
  })

  it('reads the number formats of Room EQ Wizard', () => {
    expect(first('Filter  1: ON  PK       Fc   1.250 Hz   Gain  -3,5 dB  Q  2,00')).toMatchObject({ hz: 1250, gain: -3.5, q: 2 })
    expect(first('Filter 1: ON PK Fc 50.0 Hz Gain -3 dB Q 2').hz).toBe(50)
    expect(first('Filter: ON PEQ Fc 100 Hz Gain 1.0 dB BW Oct 1').q).toBe(1.41)
    expect(first('Filter: ON PK Fc 68 Hz Gain -4.9 dB BW 1.89 oct').q).toBe(0.71)
  })

  it('leaves the preamp automatic when the text has none, and adds up several', () => {
    expect(parseApo('Filter: ON PK Fc 100 Hz Gain 1 dB Q 1').profile.preamp).toBeNull()
    expect(parseApo('Preamp: -4 dB\nPreamp: -1.5 dB').profile.preamp).toBe(-5.5)
  })

  it('says what the device cannot do', () => {
    const { count, notes } = parseApo(
      [
        '# Filter 9: ON PK Fc 1 Hz',
        'Filter 1: ON BP Fc 1000 Hz Q 1',
        'Filter 2: ON PK Fc 1000 Hz Gain 15 dB Q 20',
        'Filter 3: ON PK Fc 1000 Hz Q 1',
        'Filter 4: OFF None',
        'Filter 5: ON HSC Fc 1000 Hz Gain 6 dB Q 2',
        'GraphicEQ: 25 6; 40 4.5',
      ].join('\n'),
    )
    expect(count).toBe(2)
    expect(notes).toEqual([
      'Line 2: BP is not supported.',
      'Line 3: gain and Q limited.',
      'Line 4: a value is missing.',
      'Line 6: slope limited.',
      'Line 7: GraphicEQ is not supported.',
    ])
  })

  it('drops filters that are off before those that are on', () => {
    const line = (state: string, hz: number) => `Filter: ${state} PK Fc ${hz} Hz Gain 1 dB Q 1`
    const text = [line('OFF', 50), ...Array.from({ length: 11 }, (_, i) => line('ON', 100 + i))].join('\n')
    const { profile, notes } = parseApo(text)
    expect(profile.bands.map((band) => band.hz)).toEqual(Array.from({ length: 10 }, (_, i) => 100 + i))
    expect(notes).toEqual(['2 of 12 filters do not fit.'])
  })

  it('takes one side of a file with a setting per channel', () => {
    const filter = (hz: number) => `Filter: ON PK Fc ${hz} Hz Gain 1 dB Q 1`
    const { count, notes } = parseApo(['Channel: L', filter(100), 'Channel: R', filter(200), 'Channel: all', filter(300)].join('\n'))
    expect(count).toBe(2)
    expect(notes).toEqual(['Only channel L is used, as both sides share one EQ.'])
  })

  it('finds nothing in other text', () => {
    expect(parseApo('hello: world\n\nFilter\nFc 100')).toMatchObject({ count: 0, notes: [], profile: { preamp: null } })
  })
})

describe('writing', () => {
  const band = (patch: Partial<Band>): Band => ({ ...FLAT_BAND, enabled: true, ...patch })
  const pad = (bands: Band[]) => [...bands, ...Array.from({ length: 10 - bands.length }, () => FLAT_BAND)]

  it('writes lines that other tools read', () => {
    const bands = pad([band({ hz: 2512, gain: -3.1, q: 1.42 }), band({ type: 'highPass', hz: 20, q: 0.71, enabled: false })])
    expect(formatApo({ preamp: null, bands }, -1.5)).toBe(
      'Preamp: -1.50 dB\nFilter 1: ON PK Fc 2512 Hz Gain -3.10 dB Q 1.42\nFilter 2: OFF HPQ Fc 20 Hz Q 0.71\n',
    )
  })

  it('comes back unchanged', () => {
    for (let slope = 10; slope <= 100; slope++) {
      const q = slope / 100
      const profile: Profile = {
        preamp: -4.25,
        bands: pad([
          band({ type: 'lowShelf', hz: 105, q, gain: 12 }),
          band({ type: 'highShelf', hz: 20000, q, gain: -0.5 }),
          band({ type: 'lowShelf', hz: 1000, q, gain: 0 }),
          band({ type: 'notch', hz: 1234, q: 10 }),
          band({ gain: 3.33, q: 0.1, enabled: false }),
        ]),
      }
      expect(parseApo(formatApo(profile, -4.25))).toEqual({ profile, count: 5, notes: [] })
    }
  })
})
