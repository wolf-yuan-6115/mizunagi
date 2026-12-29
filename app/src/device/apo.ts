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

import { isUsed } from './bands'
import {
  type Band,
  BANDS,
  type Filter,
  FLAT_BAND,
  hasGain,
  isShelf,
  legal,
  MAX_PREAMP,
  MIN_PREAMP,
  type Profile,
} from './protocol'

// Equalizer APO filter text. Matches filters/BiQuadFilterFactory.cpp and BiQuadFilter.cpp of Equalizer APO.
// https://sourceforge.net/p/equalizerapo/wiki/Configuration%20reference/

const TYPES: Record<string, Filter> = {
  PK: 'peak',
  PEQ: 'peak',
  MODAL: 'peak',
  LS: 'lowShelf',
  LSC: 'lowShelf',
  HS: 'highShelf',
  HSC: 'highShelf',
  LP: 'lowPass',
  LPQ: 'lowPass',
  HP: 'highPass',
  HPQ: 'highPass',
  NO: 'notch',
}
const CODES: Record<Filter, string> = {
  peak: 'PK',
  lowShelf: 'LSC',
  highShelf: 'HSC',
  lowPass: 'LPQ',
  highPass: 'HPQ',
  notch: 'NO',
}

/** Commands that change the sound and have no counterpart on the device. */
const FOREIGN = /^(GraphicEQ|Convolution|Delay|Copy|Include)$/i

const NUMBER = '([-+]?[\\d.]+(?:e[-+]?\\d+)?)'
const FREQUENCY = new RegExp(`\\sFc\\s*${NUMBER}\\s*Hz`, 'i')
const GAIN = new RegExp(`\\sGain\\s*${NUMBER}\\s*dB`, 'i')
const Q = new RegExp(`\\sQ\\s*${NUMBER}`, 'i')
const WIDTH = new RegExp(`\\sBW\\s+Oct\\s*${NUMBER}`, 'i')
const WIDTH_FIRST = new RegExp(`\\sBW\\s*${NUMBER}\\s*Oct`, 'i') // Other tools write this. Equalizer APO does not read it.
const SLOPE = new RegExp(`^\\s*${NUMBER}\\s*dB`, 'i')
const PREAMP = new RegExp(`^\\s*${NUMBER}\\s*dB`, 'i')

const find = (text: string, pattern: RegExp) => {
  const value = Number(pattern.exec(text)?.[1] ?? NaN)
  return Number.isFinite(value) ? value : undefined
}

/** Room EQ Wizard writes 1000 Hz as 1.000 or 1,000 in some languages. */
function findHz(text: string) {
  const digits = FREQUENCY.exec(text)?.[1]
  if (digits === undefined) return undefined
  const hz = /^\d+(\.\d{3})+$/.test(digits) ? Number(digits.replaceAll('.', '')) : Number(digits)
  return hz > 0 ? hz : undefined
}

// The text gives shelves a Q and the device takes a slope. Both describe the same filter.
const spread = (gain: number) => 10 ** (gain / 40) + 10 ** (-gain / 40)
const slopeOf = (q: number, gain: number) => {
  const inverse = (1 / q ** 2 - 2) / spread(gain) + 1
  return inverse > 0 ? 1 / inverse : Infinity
}
const shelfQ = (slope: number, gain: number) => 1 / Math.sqrt(spread(gain) * (1 / slope - 1) + 2)

/** Reads the part after ON or OFF. Returns null when a required value is missing. */
function parseBand(code: string, rest: string, enabled: boolean): Band | null {
  const type = TYPES[code]
  let hz = findHz(rest)
  const gain = hasGain(type) ? find(rest, GAIN) : 0
  if (hz === undefined || gain === undefined) return null
  let q = find(rest, Q)

  if (isShelf(type)) {
    const steepness = find(rest, SLOPE)
    const slope = steepness ? steepness / 12 : q ? slopeOf(q, gain) : undefined
    // LS and HS with a slope or Q give the corner. LSC and HSC give the center, as the device does.
    if (slope && !code.endsWith('C')) hz *= 10 ** (((type === 'lowShelf' ? 1 : -1) * Math.abs(gain)) / 80 / slope)
    q = slope ?? 0.9
  } else {
    const octaves = find(rest, WIDTH) ?? find(rest, WIDTH_FIRST)
    if (octaves) q = 1 / (2 * Math.sinh((Math.LN2 / 2) * octaves))
    if (!q && type === 'peak') return null
    q ||= type === 'notch' ? 30 : Math.SQRT1_2
  }
  return q > 0 ? { type, enabled, hz, q, gain } : null
}

/** Names the values that had to change to fit the device. */
function limits(wanted: Band, band: Band) {
  const changed = (a: number, b: number, share: number) => Math.abs(a - b) > share * Math.abs(b) + 0.006
  return [
    changed(wanted.hz, band.hz, 0.03) && 'frequency',
    changed(wanted.gain, band.gain, 0) && 'gain',
    changed(wanted.q, band.q, 0.02) && (isShelf(band.type) ? 'slope' : 'Q'),
  ].filter((name) => name !== false)
}

export interface Import {
  profile: Profile
  /** Number of filters taken from the text. */
  count: number
  /** What the device could not take as written. */
  notes: string[]
}

export function parseApo(text: string): Import {
  const problems: [line: number, text: string][] = []
  const found: { band: Band; line: number }[] = []
  let preamp: number | null = null
  let side: string | undefined
  let skipping = false
  let otherSide = false

  text.split(/\r\n|\r|\n/).forEach((raw, index) => {
    const line = index + 1
    const [, command, rest] = /^\s*([^:#]+?)\s*:(.*)$/.exec(raw.replaceAll('\u00a0', '')) ?? []
    if (command === undefined) return

    if (/^Channel$/i.test(command)) {
      const names = rest.trim().toUpperCase().split(/\s+/)
      const both = names.includes('ALL') || (names.includes('L') && names.includes('R'))
      if (!both) side ??= names.join(' ')
      skipping = !both && names.join(' ') !== side
      return
    }
    const known = /^(Preamp|Filter\b.*)$/i.test(command) || FOREIGN.test(command)
    if (skipping) {
      otherSide ||= known
      return
    }
    if (FOREIGN.test(command)) problems.push([line, `${command} is not supported.`])
    if (!known) return

    const values = rest.replaceAll(',', '.')
    if (/^Preamp$/i.test(command)) {
      const db = find(values, PREAMP)
      if (db !== undefined) preamp = (preamp ?? 0) + db
      return
    }
    const [, state, code, settings] = /^\s*(ON|OFF)\s+([a-z]+)(.*)$/i.exec(values) ?? []
    const type = code?.toUpperCase()
    if (!type || type === 'NONE') return
    const enabled = state.toUpperCase() === 'ON'
    if (!(type in TYPES)) {
      if (enabled) problems.push([line, `${code} is not supported.`])
      return
    }
    const band = parseBand(type, settings, enabled)
    if (band) found.push({ band, line })
    else if (enabled) problems.push([line, 'a value is missing.'])
  })

  // Filters that are on go first when there are too many.
  const kept = found.length > BANDS ? found.toSorted((a, b) => Number(b.band.enabled) - Number(a.band.enabled)) : found
  const fitting = kept.slice(0, BANDS).toSorted((a, b) => a.line - b.line)
  const bands = fitting.map(({ band: wanted, line }) => {
    const band = legal(wanted)
    const changed = limits(wanted, band)
    if (changed.length) problems.push([line, `${changed.join(' and ')} limited.`])
    return band
  })
  const notes = problems.sort(([a], [b]) => a - b).map(([line, problem]) => `Line ${line}: ${problem}`)
  if (found.length > BANDS) notes.push(`${found.length - BANDS} of ${found.length} filters do not fit.`)
  if (otherSide) notes.push(`Only channel ${side} is used, as both sides share one EQ.`)

  if (preamp !== null) {
    const wanted: number = preamp
    preamp = Math.round(Math.min(MAX_PREAMP, Math.max(MIN_PREAMP, wanted)) * 100) / 100
    if (Math.abs(preamp - wanted) > 0.006) notes.push('Preamp limited.')
  }
  while (bands.length < BANDS) bands.push(FLAT_BAND)
  return { profile: { preamp, bands }, count: fitting.length, notes }
}

/** Writes the profile with the preamp that the device applies, which may be automatic. */
export function formatApo(profile: Profile, preamp: number) {
  const filters = profile.bands.filter(isUsed).map(({ type, enabled, hz, q, gain }, index) => {
    const parts = [`Filter ${index + 1}:`, enabled ? 'ON' : 'OFF', CODES[type], `Fc ${hz} Hz`]
    if (hasGain(type)) parts.push(`Gain ${gain.toFixed(2)} dB`)
    parts.push(`Q ${isShelf(type) ? shelfQ(q, gain).toFixed(4) : q.toFixed(2)}`)
    return parts.join(' ')
  })
  return [`Preamp: ${preamp.toFixed(2)} dB`, ...filters, ''].join('\n')
}
