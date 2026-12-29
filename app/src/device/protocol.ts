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

// Mizunagi HID protocol revision 1. Mirrors firmware/src/usb/protocol.hpp.
// Offsets count from the report ID, as in the firmware.

export const FILTER = { vendorId: 0x1209, productId: 0x51ea, usagePage: 0xff31, usage: 1 }
export const FEATURE = 0x10
export const VU = 2
export const SPECTRUM = 3
/** VU report flag for an LED frame, which starts at this payload offset as R, G and B per LED. */
export const LED_FRAME = 8
export const LED_OFFSET = 8
export const LEDS = 10
export const REVISION = 1
export const REPORT_BYTES = 64

export const Op = {
  caps: 0x01,
  diagnostic: 0x02,
  eqState: 0x10,
  readProfile: 0x11,
  selectProfile: 0x12,
  preview: 0x13,
  saveProfile: 0x14,
  setStartup: 0x15,
  subscribe: 0x20,
  ping: 0x21,
  release: 0x23,
} as const

/** Pages of the diagnostic command. 6 and 7 hold a DAC register dump. */
export const Page = { playback: 0, counters: 1, timing: 2, temperature: 3, dac: 4, lock: 5 } as const

export const Status = {
  ok: 0,
  pending: 1,
  invalid: 2,
  unsupported: 3,
  stale: 4,
  expired: 5,
  busy: 6,
  unavailable: 7,
  interrupted: 8,
  timeout: 9,
  failed: 10,
  conflict: 11,
  storageBusy: 12,
} as const

export const PROFILES = 5
export const BANDS = 10
export const SPECTRUM_BANDS = 96
export const MIN_HZ = 20
export const MAX_HZ = 20000
export const MAX_GAIN = 12
export const MIN_PREAMP = -30
export const MAX_PREAMP = 6

export const FILTERS = ['peak', 'lowShelf', 'highShelf', 'lowPass', 'highPass', 'notch'] as const
export type Filter = (typeof FILTERS)[number]

export interface Band {
  type: Filter
  enabled: boolean
  hz: number
  /** Q, or slope for shelves. */
  q: number
  /** dB. Always zero for pass and notch filters. */
  gain: number
}

export interface Profile {
  /** Manual preamp in dB, or null when the device picks the headroom. */
  preamp: number | null
  bands: Band[]
}

export interface EqState {
  version: number
  active: number
  startup: number
  dirty: boolean
  /** Preamp the device applies right now, in dB. */
  preamp: number
}

export interface Playback {
  rate: number
  /** Bits per sample over USB, or null while nothing plays. */
  bitDepth: number | null
  highSpeed: boolean
  streaming: boolean
  plugged: boolean
  muted: boolean
  /** Attenuation in 0.5 dB steps. */
  attenuation: number
}

/** Event counts since power-on, in the order of diagnostic page 1. */
export const COUNTERS = [
  'packets',
  'badPackets',
  'overruns',
  'underruns',
  'faults',
  'transferErrors',
  'powerEdges',
  'powerDips',
  'powerLosses',
  'resets',
  'resumes',
  'ledErrors',
] as const
export type Counters = Record<(typeof COUNTERS)[number], number>

export interface Timing {
  /** Frames waiting in the buffer, and its size. */
  queued: number
  capacity: number
  /** Longest times in CPU cycles since playback started. */
  rearm: number
  refill: number
  /** Stack bytes never used since power-on. */
  stack: number
}

export const FLAT_BAND: Band = { type: 'peak', enabled: false, hz: 1000, q: 1, gain: 0 }

export const isShelf = (type: Filter) => type === 'lowShelf' || type === 'highShelf'
export const hasGain = (type: Filter) => type === 'peak' || isShelf(type)
export const maxQ = (type: Filter) => (isShelf(type) ? 1 : 10)

const clamp = (n: number, min: number, max: number) => Math.min(max, Math.max(min, n))

/** Nearest band the device accepts. */
export function legal(band: Band): Band {
  return {
    ...band,
    hz: Math.round(clamp(band.hz, MIN_HZ, MAX_HZ)),
    q: Math.round(clamp(band.q, 0.1, maxQ(band.type)) * 100) / 100,
    gain: hasGain(band.type) ? Math.round(clamp(band.gain, -MAX_GAIN, MAX_GAIN) * 100) / 100 : 0,
  }
}

export function encodeRequest(op: number, id: number, payload: Uint8Array, page = 0, owner = 0) {
  const bytes = new Uint8Array(REPORT_BYTES)
  const view = new DataView(bytes.buffer)
  bytes.set([FEATURE, REVISION, op])
  view.setUint32(4, id, true)
  view.setUint32(8, owner, true)
  bytes[12] = payload.length
  bytes[13] = page
  bytes.set(payload, 16)
  return bytes
}

export interface Reply {
  op: number
  status: number
  id: number
  owner: number
  page: number
  payload: DataView
}

export function decodeReply(view: DataView): Reply | null {
  if (view.byteLength !== REPORT_BYTES || view.getUint8(0) !== FEATURE || view.getUint8(1) !== REVISION) return null
  return {
    op: view.getUint8(2),
    status: view.getUint8(3),
    id: view.getUint32(4, true),
    owner: view.getUint32(8, true),
    page: view.getUint8(13),
    payload: new DataView(view.buffer, view.byteOffset + 16, Math.min(48, view.getUint8(12))),
  }
}

/** Settings version followed by the rest of an EQ write. */
export function versioned(version: number, rest: ArrayLike<number> = []) {
  const bytes = new Uint8Array(4 + rest.length)
  new DataView(bytes.buffer).setUint32(0, version, true)
  bytes.set(rest, 4)
  return bytes
}

export function encodeBand(band: Band) {
  const { type, enabled, hz, q, gain } = legal(band)
  const bytes = new Uint8Array(8)
  const view = new DataView(bytes.buffer)
  bytes[0] = FILTERS.indexOf(type)
  bytes[1] = Number(enabled)
  view.setUint16(2, hz, true)
  view.setUint16(4, Math.round(q * 100), true)
  view.setInt16(6, Math.round(gain * 100), true)
  return bytes
}

export function decodeBand(view: DataView, offset: number): Band {
  return {
    type: FILTERS[view.getUint8(offset)] ?? 'peak',
    enabled: view.getUint8(offset + 1) !== 0,
    hz: view.getUint16(offset + 2, true),
    q: view.getUint16(offset + 4, true) / 100,
    gain: view.getInt16(offset + 6, true) / 100,
  }
}

export function encodePreamp(preamp: number | null) {
  const bytes = new Uint8Array(3)
  bytes[0] = Number(preamp !== null)
  const gain = clamp(preamp ?? 0, MIN_PREAMP, MAX_PREAMP)
  new DataView(bytes.buffer).setInt16(1, Math.round(gain * 100), true)
  return bytes
}

export function decodeEqState(p: DataView): EqState {
  return {
    version: p.getUint32(0, true),
    active: p.getUint8(4),
    startup: p.getUint8(5),
    dirty: p.getUint8(6) !== 0,
    preamp: p.getInt16(8, true) / 100,
  }
}

export function decodePlayback(p: DataView): Playback {
  const link = p.getUint8(16)
  const streaming = (link & 16) !== 0
  // Older firmware ends the page before this byte and only takes 32-bit samples.
  const bitDepth = p.byteLength > 30 ? p.getUint8(30) : 32
  return {
    rate: p.getUint32(12, true),
    bitDepth: streaming && bitDepth ? bitDepth : null,
    highSpeed: (link & 1) !== 0,
    streaming,
    plugged: (link & 32) !== 0,
    muted: p.getUint8(28) !== 0,
    attenuation: p.getUint8(29),
  }
}

/** Playback session and uptime in seconds, from the same page as `decodePlayback`. */
export const decodeRun = (p: DataView) => ({
  session: p.getUint32(0, true),
  uptime: Number(p.getBigUint64(4, true)) / 1000,
})

export const decodeCounters = (p: DataView) =>
  Object.fromEntries(COUNTERS.map((name, i) => [name, p.getUint32(i * 4, true)])) as Counters

export const decodeTiming = (p: DataView): Timing => ({
  queued: p.getUint16(4, true),
  capacity: p.getUint16(6, true),
  rearm: p.getUint32(28, true),
  refill: p.getUint32(32, true),
  stack: p.getUint16(36, true),
})

/** MCU die temperature in °C. */
export const decodeTemperature = (p: DataView) => p.getInt16(4, true) / 10

export const decodeDac = (p: DataView) =>
  `${p.getUint8(5) === 4 ? 'ES9018K2M' : 'Unknown'} ${String.fromCharCode(p.getUint8(6))}`

/** Sample rate that the DAC measures in Hz, or null while it is not locked. */
export const decodeLock = (p: DataView) => (p.getUint8(4) ? p.getUint32(5, true) : null)

/** Builds complete meter frames from input reports. `data` excludes the report ID. */
export class MeterDecoder {
  #half: { key: string; levels: Uint8Array } | null = null

  reset() {
    this.#half = null
  }

  decode(reportId: number, data: DataView) {
    if (data.byteLength !== REPORT_BYTES - 1) return null
    const owner = data.getUint32(3, true)
    const flags = data.getUint8(2)
    const valid = (flags & 1) !== 0
    const levels = new Uint8Array(data.buffer, data.byteOffset + 15, 48)
    if (reportId === VU) {
      const leds = flags & LED_FRAME ? levels.slice(LED_OFFSET, LED_OFFSET + 3 * LEDS) : null
      return { kind: 'vu' as const, owner, peak: valid ? Math.max(levels[2], levels[3]) : 0, leds }
    }
    if (reportId !== SPECTRUM) return null
    const part = data.getUint8(1)
    if (!valid) {
      this.#half = null
      return part === 0 ? { kind: 'spectrum' as const, owner, levels: null } : null
    }
    // Source, owner, sequence and timestamp must match across both parts.
    const key = [data.getUint8(0), owner, data.getUint32(7, true), data.getUint32(11, true)].join()
    if (part === 0) {
      this.#half = { key, levels: levels.slice() }
      return null
    }
    const first = this.#half
    this.#half = null
    if (first?.key !== key) return null
    const frame = new Uint8Array(SPECTRUM_BANDS)
    frame.set(first.levels)
    frame.set(levels, 48)
    return { kind: 'spectrum' as const, owner, levels: frame }
  }
}

/** Meter level in dBFS. Raw levels are 0.5 dB steps up from -120 dBFS. */
export const decibels = (level: number) => level / 2 - 120
