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

import { response } from './eq'
import { FULL, LedBar } from './leds'
import {
  decibels,
  BANDS,
  COUNTERS,
  type Counters,
  decodeBand,
  encodeBand,
  FEATURE,
  FILTER,
  FLAT_BAND,
  LED_FRAME,
  LED_OFFSET,
  Op,
  Page,
  PROFILES,
  type Profile,
  SPECTRUM,
  SPECTRUM_BANDS,
  Status,
  VU,
} from './protocol'

const RATE = 384_000
const TTL_MS = 1500
const FRAME_MS = 1000 / 60
const TRANSITION_MS = 2

const flat = (): Profile => ({ preamp: null, bands: Array.from({ length: BANDS }, () => ({ ...FLAT_BAND })) })
const equal = (a: Profile, b: Profile) => JSON.stringify(a) === JSON.stringify(b)

/**
 * Simulated board for tests and `pnpm dev` with `?fake`. Follows
 * firmware/src/usb/{protocol,control,streams}.cpp and equalizer.cpp.
 */
export class FakeDevice extends EventTarget {
  opened = false
  collections = [{ usagePage: FILTER.usagePage, usage: FILTER.usage }]

  slots = Array.from({ length: PROFILES }, flat)
  working = flat()
  version = 1
  active = 1
  startup = 1
  streaming = true
  muted = false
  attenuation = 37
  /** Null acts like older firmware, which does not report it. */
  bitDepth: number | null = 32
  /** Older firmware does not report its LEDs. */
  reportsLeds = true
  session = 1
  temperature = 47.3
  counters = { ...Object.fromEntries(COUNTERS.map((name) => [name, 0])), powerEdges: 1, resets: 2 } as Counters
  /** Number of requests to answer with each status before handling them. */
  reject = new Map<number, number>()
  handled: number[] = []
  /** Diagnostic pages read so far. */
  pages: number[] = []

  #reply = new Uint8Array(64)
  #cache = new Map<number, { request: string; reply: Uint8Array<ArrayBuffer> }>()
  #changedAt = -Infinity
  #bar = new LedBar()
  #owner = 0
  #issued = 0
  #sources = 0
  #renewed = 0
  #sequence = 0
  #timer: ReturnType<typeof setInterval> | undefined

  async open() {
    this.opened = true
    this.#timer = setInterval(() => this.#measure(), FRAME_MS)
  }

  async close() {
    this.opened = false
    clearInterval(this.#timer)
  }

  async sendFeatureReport(reportId: number, body: BufferSource) {
    const bytes = new Uint8Array(64)
    bytes[0] = reportId
    bytes.set(new Uint8Array(ArrayBuffer.isView(body) ? body.buffer : body, ArrayBuffer.isView(body) ? body.byteOffset : 0, 63), 1)
    const id = new DataView(bytes.buffer).getUint32(4, true)
    const request = bytes.join()
    const cached = this.#cache.get(id)
    if (cached) {
      this.#reply = cached.request === request ? cached.reply : this.#answer(bytes, Status.conflict)
      return
    }
    // Every request starts out pending and completes before the next poll.
    this.#reply = this.#answer(bytes, Status.pending)
    this.#cache.set(id, { request, reply: this.#handle(bytes) })
    if (this.#cache.size > 10) this.#cache.delete(this.#cache.keys().next().value!)
  }

  async receiveFeatureReport(reportId: number) {
    if (reportId !== FEATURE) throw new Error('Unexpected report')
    return new DataView(this.#reply.slice().buffer)
  }

  #answer(request: Uint8Array<ArrayBuffer>, status: number, payload = new Uint8Array(), owner = 0) {
    const reply = request.slice(0, 64)
    reply.fill(0, 16)
    reply[3] = status
    reply[12] = payload.length
    reply.set(payload, 16)
    if (owner) new DataView(reply.buffer).setUint32(8, owner, true)
    return reply
  }

  #handle(request: Uint8Array<ArrayBuffer>) {
    const op = request[2]
    const page = request[13]
    const owner = new DataView(request.buffer).getUint32(8, true)
    const input = new DataView(request.buffer, 16)
    const bytes = new Uint8Array(48)
    const out = new DataView(bytes.buffer)
    const ok = (length: number) => this.#answer(request, Status.ok, bytes.subarray(0, length))
    const fail = (status: number) => this.#answer(request, status, bytes.subarray(0, 4))
    this.handled.push(op)
    out.setUint32(0, this.version, true)

    const rejected = this.reject.get(op)
    if (rejected) {
      this.reject.delete(op)
      return fail(rejected)
    }
    switch (op) {
      case Op.caps:
        out.setUint16(8, FILTER.vendorId, true)
        out.setUint16(10, FILTER.productId, true)
        bytes.set(new TextEncoder().encode('Mizunagi simulated board\0'), 12)
        return ok(37)
      case Op.diagnostic:
        this.pages.push(page)
        out.setUint32(0, this.session, true)
        if (page !== Page.playback) return this.#diagnostic(page, out, ok, fail)
        out.setBigUint64(4, BigInt(Math.round(performance.now())), true)
        out.setUint32(12, RATE, true)
        bytes[16] = 0b101011 | (Number(this.streaming) << 4)
        bytes[28] = Number(this.muted)
        bytes[29] = this.attenuation
        if (this.bitDepth === null) return ok(30)
        bytes[30] = this.streaming ? this.bitDepth : 0
        return ok(31)
      case Op.eqState:
        bytes[4] = this.active
        bytes[5] = this.startup
        bytes[6] = Number(!equal(this.working, this.slots[this.active - 1]))
        bytes[7] = Number(this.working.preamp !== null)
        out.setInt16(8, this.#preamp() * 100, true)
        return ok(38)
      case Op.readProfile:
        bytes[5] = Number(this.working.preamp !== null)
        out.setInt16(6, (this.working.preamp ?? 0) * 100, true)
        for (let i = 0; i < 5; i++) bytes.set(encodeBand(this.working.bands[page * 5 + i]), 8 + i * 8)
        return ok(48)
      case Op.selectProfile:
      case Op.preview:
      case Op.saveProfile:
      case Op.setStartup: {
        if (input.getUint32(0, true) !== this.version) return fail(Status.stale)
        if (op === Op.saveProfile) {
          this.slots[this.active - 1] = structuredClone(this.working)
          return ok(4)
        }
        const slot = input.getUint8(4)
        if (op === Op.setStartup) {
          this.startup = slot
          return ok(4)
        }
        if (performance.now() - this.#changedAt < TRANSITION_MS) return fail(Status.busy)
        if (op === Op.selectProfile) {
          this.active = slot
          this.working = structuredClone(this.slots[slot - 1])
        } else if (slot === 0) {
          this.working.preamp = input.getUint8(5) ? input.getInt16(6, true) / 100 : null
        } else {
          this.working.bands[slot - 1] = decodeBand(input, 5)
        }
        this.#changedAt = performance.now()
        out.setUint32(0, ++this.version, true)
        return ok(4)
      }
      case Op.subscribe:
      case Op.ping:
      case Op.release:
        this.#expire()
        if (owner !== this.#owner) return fail(owner ? Status.expired : Status.busy)
        if (!owner && op !== Op.subscribe) return fail(Status.expired)
        if (op === Op.release) {
          this.#owner = 0
          return ok(0)
        }
        if (op === Op.subscribe) {
          this.#owner ||= ++this.#issued
          this.#sources = input.getUint8(1)
        }
        this.#renewed = performance.now()
        return this.#answer(request, Status.ok, bytes.subarray(0, 4), this.#owner)
      default:
        return fail(Status.unsupported)
    }
  }

  #diagnostic(page: number, out: DataView, ok: (length: number) => Uint8Array<ArrayBuffer>, fail: (status: number) => Uint8Array<ArrayBuffer>) {
    switch (page) {
      case Page.counters:
        COUNTERS.forEach((name, i) => out.setUint32(i * 4, this.counters[name], true))
        return ok(48)
      case Page.timing:
        out.setUint16(4, this.streaming ? 960 + 96 * Math.random() : 0, true)
        out.setUint16(6, 2048, true)
        out.setUint32(28, 1840, true)
        out.setUint32(32, 61_200, true)
        out.setUint16(36, 5216, true)
        return ok(38)
      case Page.temperature:
        out.setInt16(4, Math.round(this.temperature * 10), true)
        return ok(6)
      case Page.dac:
      case Page.lock:
        if (!this.streaming) return fail(Status.unavailable)
        if (page === Page.dac) {
          out.setUint8(5, 4)
          out.setUint8(6, 'V'.charCodeAt(0))
          return ok(7)
        }
        out.setUint8(4, 1)
        out.setUint32(5, RATE + 3, true)
        return ok(9)
      default:
        return fail(Status.unsupported)
    }
  }

  #preamp() {
    if (this.working.preamp !== null) return this.working.preamp
    const gains = Array.from({ length: 200 }, (_, i) => response(this.working.bands, 10 * 1000 ** (i / 180), RATE))
    return -Math.ceil(Math.max(0, ...gains) * 100) / 100
  }

  #expire() {
    if (performance.now() - this.#renewed >= TTL_MS) this.#owner = 0
  }

  /** Emits one VU report and one two-part spectrum of made-up music. */
  #measure() {
    this.#expire()
    if (!this.#owner) return
    const flags = this.streaming ? 1 : 0
    const timestamp = performance.now()
    const t = timestamp / 1000
    const beat = Math.exp(-((t * 2) % 1) * 4)
    this.#sequence++
    const raw = (db: number) => Math.round(Math.min(240, Math.max(0, (db + 120) * 2)))
    const peak = raw(-3 - 14 * (1 - beat))
    const vu = new Uint8Array(48)
    if (flags) vu.set([peak - 20, peak - 22, peak, peak - 1])
    const { streaming, muted, attenuation } = this
    const playback = { rate: RATE, bitDepth: null, highSpeed: true, plugged: true, streaming, muted, attenuation }
    const leds = this.#bar.update(timestamp, playback, decibels(peak))
    if (this.reportsLeds) vu.set(leds.flat().map((channel) => Math.round(channel * FULL)), LED_OFFSET)
    this.#emit(VU, 0, 0, flags | (this.reportsLeds ? LED_FRAME : 0), vu, timestamp)

    const after = (this.#sources & 2) !== 0
    const preamp = after ? this.#preamp() : 0
    const levels = Array.from({ length: SPECTRUM_BANDS }, (_, i) => {
      const hz = 20 * 1000 ** ((i + 0.5) / SPECTRUM_BANDS)
      const kick = 20 * beat * Math.exp(-(((i - 16) / 7) ** 2))
      const notes = 9 * Math.sin(i * 1.7 + Math.floor(t * 4) * 2.1) * Math.sin(i * 0.41 + t)
      const tilt = -34 - 0.26 * i - (i < 5 ? (5 - i) * 6 : 0) - (i > 86 ? (i - 86) * 3 : 0)
      const eq = after ? response(this.working.bands, hz, RATE) + preamp : 0
      return raw(tilt + kick + notes + 4 * Math.random() + eq)
    })
    for (const part of [0, 1]) this.#emit(SPECTRUM, Number(after), part, flags, levels.slice(part * 48, part * 48 + 48), timestamp)
  }

  #emit(reportId: number, source: number, part: number, flags: number, levels: ArrayLike<number>, timestamp: number) {
    const bytes = new Uint8Array(63)
    const data = new DataView(bytes.buffer)
    bytes.set([source, part, flags])
    data.setUint32(3, this.#owner, true)
    data.setUint32(7, this.#sequence, true)
    data.setUint32(11, timestamp, true)
    if (flags) bytes.set(levels, 15)
    this.dispatchEvent(Object.assign(new Event('inputreport'), { reportId, data }))
  }
}

/** A `navigator.hid` with one simulated board that the user has allowed. */
export class FakeHid extends EventTarget {
  device = new FakeDevice()
  allowed = true

  async getDevices() {
    return this.allowed ? [this.device] : []
  }

  async requestDevice() {
    this.allowed = true
    return [this.device]
  }

  unplug() {
    void this.device.close()
    this.dispatchEvent(Object.assign(new Event('disconnect'), { device: this.device }))
  }
}

export const fakeHid = () => new FakeHid() as unknown as HID & FakeHid
