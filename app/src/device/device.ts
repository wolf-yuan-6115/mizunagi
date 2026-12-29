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

import {
  BANDS,
  type Band,
  type Counters,
  decodeBand,
  decodeCounters,
  decodeDac,
  decodeEqState,
  decodeLock,
  decodePlayback,
  decodeReply,
  decodeRun,
  decodeTemperature,
  decodeTiming,
  encodeBand,
  encodePreamp,
  encodeRequest,
  type EqState,
  FEATURE,
  FILTER,
  legal,
  MeterDecoder,
  Op,
  Page,
  type Playback,
  type Profile,
  type Reply,
  Status,
  type Timing,
  versioned,
} from './protocol'

export interface Snapshot {
  phase: 'closed' | 'opening' | 'open'
  notice: string | null
  build: string
  playback: Playback | null
  eq: EqState | null
  profile: Profile | null
  /** Read only while someone watches it. */
  diagnostics: Diagnostics | null
  saving: boolean
  spectrumSource: Source
}

export interface Diagnostics {
  uptime: number
  counters: Counters
  timing: Timing
  temperature: number | null
  dac: string | null
  /** Sample rate measured by the DAC, or null when it is not locked or nothing plays. */
  measuredRate: number | null
}

export type Source = 'before' | 'after'

/** Latest meter frame. Read it from an animation frame, not from React state. */
export interface Live {
  peak: number
  /** The LED bar as the device shows it, or null when the firmware does not report it. */
  leds: Uint8Array | null
  spectrum: Uint8Array | null
}

const CLOSED: Snapshot = {
  phase: 'closed',
  notice: null,
  build: '',
  playback: null,
  eq: null,
  profile: null,
  diagnostics: null,
  saving: false,
  spectrumSource: 'after',
}

const TICK_MS = 250
const PING_MS = 500
const SLOW_MS = 2000
const REPLY_TIMEOUT_MS = 500
const METERS = 0b11
const PREAMP = 0

const sleep = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms))

class StatusError extends Error {
  status: number
  constructor(status: number) {
    super(`Mizunagi returned status ${status}`)
    this.status = status
  }
}

const failedWith = (error: unknown, ...statuses: number[]) =>
  error instanceof StatusError && statuses.includes(error.status)

export class Mizunagi {
  readonly live: Live = { peak: 0, leds: null, spectrum: null }

  #hid: HID | undefined
  #device: HIDDevice | null = null
  #snapshot = CLOSED
  #listeners = new Set<() => void>()

  #requestId = crypto.getRandomValues(new Uint32Array(1))[0]
  #queue: Promise<unknown> = Promise.resolve()

  #owner = 0
  #pingAt = 0
  #hidden = false
  #meters = new MeterDecoder()
  #timer: ReturnType<typeof setTimeout> | undefined
  #failures = 0

  #watching = false
  #slowAt = -Infinity
  /** Playback session whose DAC has been read. */
  #dacSession: number | null = null

  /** Latest unsent value per band, with the preamp at key 0. */
  #edits = new Map<number, Uint8Array>()
  #flushing: Promise<void> | null = null

  constructor(hid: HID | undefined) {
    this.#hid = hid
    hid?.addEventListener('disconnect', ({ device }) => {
      if (device === this.#device) this.#close(null)
    })
    hid?.addEventListener('connect', () => void this.reconnect())
  }

  get supported() {
    return this.#hid !== undefined
  }

  subscribe = (listener: () => void) => {
    this.#listeners.add(listener)
    return () => this.#listeners.delete(listener)
  }

  snapshot = () => this.#snapshot

  #set(patch: Partial<Snapshot>) {
    this.#snapshot = { ...this.#snapshot, ...patch }
    for (const listener of this.#listeners) listener()
  }

  // Connection

  /** Opens the browser's device chooser. Call it from a click. */
  async connect() {
    try {
      const [device] = (await this.#hid?.requestDevice({ filters: [FILTER] })) ?? []
      if (device) await this.#open(device)
    } catch {
      this.#set({ notice: 'The browser could not show its device list. Try again.' })
    }
  }

  /** Opens a device the user has already allowed. */
  async reconnect() {
    const devices = (await this.#hid?.getDevices()) ?? []
    const device = devices.find((d) =>
      d.collections.some((c) => c.usagePage === FILTER.usagePage && c.usage === FILTER.usage),
    )
    if (device) await this.#open(device)
  }

  async #open(device: HIDDevice) {
    if (this.#device) return
    this.#device = device
    this.#set({ phase: 'opening', notice: null })
    try {
      if (!device.opened) await device.open()
    } catch {
      this.#close('The system blocked access to Mizunagi. On Linux, add the udev rule from firmware/README.md and replug it.')
      return
    }
    device.addEventListener('inputreport', this.#onInput)
    try {
      const caps = (await this.#command(Op.caps)).payload
      const text = new Uint8Array(caps.buffer, caps.byteOffset + 12, caps.byteLength - 12)
      const build = new TextDecoder().decode(text).replace(/\0.*$/s, '').replace(/^Mizunagi /, '')
      await this.#readPlayback()
      await this.#readEq()
      this.#set({ phase: 'open', build })
      this.#failures = 0
      void this.#tick()
    } catch (error) {
      if (this.#device !== device) return
      this.#close(
        failedWith(error, Status.unsupported)
          ? 'This firmware uses a different protocol. Flash the current firmware and reconnect.'
          : 'Mizunagi stopped answering. Replug it and connect again.',
      )
    }
  }

  #close(notice: string | null) {
    const device = this.#device
    this.#device = null
    clearTimeout(this.#timer)
    this.#owner = 0
    this.#edits.clear()
    this.#clearMeters()
    device?.removeEventListener('inputreport', this.#onInput)
    if (device?.opened) void device.close().catch(() => {})
    this.#set({ ...CLOSED, notice, spectrumSource: this.#snapshot.spectrumSource })
  }

  // Requests

  /** Runs one request at a time, since the device keeps a single Feature reply. */
  #command(op: number, payload = new Uint8Array(), page = 0, owner = 0): Promise<Reply> {
    const run = this.#queue.then(() => this.#exchange(op, payload, page, owner))
    this.#queue = run.catch(() => {})
    return run
  }

  async #exchange(op: number, payload: Uint8Array, page: number, owner: number): Promise<Reply> {
    this.#requestId = (this.#requestId + 1) >>> 0 || 1
    const id = this.#requestId
    const body = encodeRequest(op, id, payload, page, owner).subarray(1)
    const deadline = performance.now() + REPLY_TIMEOUT_MS
    for (;;) {
      const device = this.#device
      if (!device) throw new Error('Mizunagi disconnected')
      // The device answers a repeated ID from its cache and runs the request once.
      // Resending polls a pending reply and recovers one that another tab replaced.
      await device.sendFeatureReport(FEATURE, body)
      const reply = decodeReply(await device.receiveFeatureReport(FEATURE))
      if (reply?.id === id && reply.op === op && reply.status !== Status.pending) {
        if (reply.status !== Status.ok) throw new StatusError(reply.status)
        return reply
      }
      if (performance.now() > deadline) throw new Error('Mizunagi did not answer')
      await sleep(4)
    }
  }

  async #readPlayback() {
    const { payload } = await this.#command(Op.diagnostic)
    const playback = decodePlayback(payload)
    if (JSON.stringify(playback) !== JSON.stringify(this.#snapshot.playback)) this.#set({ playback })
    return decodeRun(payload)
  }

  async #readEqState() {
    return decodeEqState((await this.#command(Op.eqState)).payload)
  }

  /** Reads the working profile, starting over if it changes between pages. */
  async #readEq() {
    for (let attempt = 0; attempt < 5; attempt++) {
      const eq = await this.#readEqState()
      const pages: DataView[] = []
      for (const page of [0, 1]) pages.push((await this.#command(Op.readProfile, new Uint8Array(1), page)).payload)
      if (pages.some((page) => page.getUint32(0, true) !== eq.version)) continue
      const bands = Array.from({ length: BANDS }, (_, i) => decodeBand(pages[Math.floor(i / 5)], 8 + (i % 5) * 8))
      const manual = pages[0].getUint8(5) !== 0
      if (this.#edits.size) return // Newer edits are on screen and still on their way to the device.
      this.#set({ eq, profile: { preamp: manual ? pages[0].getInt16(6, true) / 100 : null, bands } })
      return
    }
    throw new Error('The profile kept changing')
  }

  // Polling and meters

  async #tick() {
    clearTimeout(this.#timer)
    const device = this.#device
    if (!device) return
    try {
      const run = await this.#readPlayback()
      if (!this.#flushing && !this.#snapshot.saving) {
        const eq = await this.#readEqState()
        // Another client can edit the same device.
        if (!this.#flushing && eq.version !== this.#snapshot.eq?.version) await this.#readEq()
        else if (!this.#flushing && JSON.stringify(eq) !== JSON.stringify(this.#snapshot.eq)) this.#set({ eq })
      }
      await this.#renewMeters()
      if (this.#watching && !this.#hidden) await this.#readDiagnostics(run)
      this.#failures = 0
    } catch {
      if (this.#device !== device) return
      if (++this.#failures >= 4) {
        this.#close('Mizunagi stopped answering. Replug it and connect again.')
        return
      }
    }
    if (this.#device !== device) return
    clearTimeout(this.#timer)
    this.#timer = setTimeout(() => void this.#tick(), TICK_MS)
  }

  /** Starts or stops reading the diagnostics. */
  watch(watching: boolean) {
    this.#watching = watching
    if (!watching) return
    this.#slowAt = -Infinity
    this.#dacSession = null
    this.#set({ diagnostics: null })
  }

  async #readDiagnostics({ session, uptime }: ReturnType<typeof decodeRun>) {
    const page = async (number: number) => (await this.#command(Op.diagnostic, undefined, number)).payload
    /** Null when the device has no answer right now. */
    const maybe = async <T>(number: number, decode: (payload: DataView) => T) => {
      try {
        return decode(await page(number))
      } catch (error) {
        if (error instanceof StatusError) return null
        throw error
      }
    }
    const counters = decodeCounters(await page(Page.counters))
    const timing = decodeTiming(await page(Page.timing))
    let { temperature = null, dac = null, measuredRate = null } = this.#snapshot.diagnostics ?? {}

    const { streaming } = this.#snapshot.playback!
    if (!streaming || this.#dacSession !== session) measuredRate = null
    if (performance.now() - this.#slowAt >= SLOW_MS) {
      this.#slowAt = performance.now()
      temperature = await maybe(Page.temperature, decodeTemperature)
      // The firmware stops playback when it cannot read the DAC. Do not poll it, and stop after one answer per session.
      if (streaming && this.#dacSession !== session) {
        dac = await maybe(Page.dac, decodeDac)
        if (dac) measuredRate = await maybe(Page.lock, decodeLock)
        if (measuredRate) this.#dacSession = session
      }
    }
    if (this.#watching && this.#device) {
      this.#set({ diagnostics: { uptime, counters, timing, temperature, dac, measuredRate } })
    }
  }

  async #renewMeters() {
    if (this.#hidden || !this.#snapshot.playback?.highSpeed) return
    try {
      if (!this.#owner) await this.#subscribeMeters()
      else if (performance.now() - this.#pingAt >= PING_MS - TICK_MS / 2) {
        this.#pingAt = performance.now()
        await this.#command(Op.ping, new Uint8Array([METERS]), 0, this.#owner)
      }
    } catch (error) {
      // The next tick subscribes again. Busy means that another tab has the meters.
      if (!failedWith(error, Status.expired, Status.busy, Status.unavailable)) throw error
      this.#owner = 0
      this.#clearMeters()
    }
  }

  async #subscribeMeters() {
    // The LED bar reads levels before the EQ. The spectrum source is selectable.
    const sources = this.#snapshot.spectrumSource === 'after' ? 0b10 : 0
    this.#pingAt = performance.now()
    const reply = await this.#command(Op.subscribe, new Uint8Array([METERS, sources]), 0, this.#owner)
    this.#owner = reply.owner
  }

  #onInput = ({ reportId, data }: HIDInputReportEvent) => {
    const frame = this.#meters.decode(reportId, data)
    if (!frame || !this.#owner || frame.owner !== this.#owner) return
    if (frame.kind === 'vu') {
      this.live.peak = frame.peak
      this.live.leds = frame.leds
    } else this.live.spectrum = frame.levels
  }

  #clearMeters() {
    this.#meters.reset()
    this.live.peak = 0
    this.live.leds = null
    this.live.spectrum = null
  }

  async setSpectrumSource(spectrumSource: Source) {
    this.#set({ spectrumSource })
    this.#meters.reset()
    if (this.#owner) await this.#subscribeMeters().catch(() => {}) // The next ping reports a lost session.
  }

  /** Frees the meters for other clients while the page is hidden. */
  setHidden(hidden: boolean) {
    this.#hidden = hidden
    if (!hidden || !this.#owner) return
    void this.#command(Op.release, undefined, 0, this.#owner).catch(() => {})
    this.#owner = 0
    this.#clearMeters()
  }

  // EQ

  setBand(index: number, patch: Partial<Band>) {
    const { profile } = this.#snapshot
    if (!profile) return
    const band = legal({ ...profile.bands[index], ...patch })
    this.#edit(index + 1, encodeBand(band), { ...profile, bands: profile.bands.with(index, band) })
  }

  setPreamp(preamp: number | null) {
    const { profile } = this.#snapshot
    if (profile) this.#edit(PREAMP, encodePreamp(preamp), { ...profile, preamp })
  }

  /** Replaces all bands and the preamp. The result is not saved until the user saves it. */
  applyProfile({ preamp, bands }: Profile) {
    // The device takes one change at a time, so keep the level down while the bands arrive.
    const quieter = preamp === null || preamp <= (this.#snapshot.eq?.preamp ?? 0)
    if (quieter) this.setPreamp(preamp)
    bands.forEach((band, index) => this.setBand(index, band))
    if (!quieter) this.setPreamp(preamp)
  }

  #edit(key: number, value: Uint8Array, profile: Profile) {
    this.#edits.set(key, value)
    const { eq } = this.#snapshot
    this.#set({ profile, notice: null, eq: eq && { ...eq, dirty: true } })
    this.#flushing ??= this.#flush().finally(() => {
      this.#flushing = null
    })
  }

  /** Sends the latest value of each edited band. Values replaced while one is in flight are skipped. */
  async #flush() {
    let version = this.#snapshot.eq?.version ?? 0
    try {
      for (;;) {
        const [edit] = this.#edits
        if (!edit) {
          await this.#readEq()
          if (this.#edits.size) continue
          return
        }
        const [key, value] = edit
        try {
          const { payload } = await this.#command(Op.preview, versioned(version, [key, ...value]))
          version = payload.getUint32(0, true)
          if (this.#edits.get(key) === value) this.#edits.delete(key)
        } catch (error) {
          // The device fades between filter sets and refuses edits until it finishes.
          if (failedWith(error, Status.busy)) await sleep(8)
          else if (failedWith(error, Status.stale)) version = (await this.#readEqState()).version
          else throw error
        }
      }
    } catch {
      this.#edits.clear()
      if (!this.#device) return
      this.#set({ notice: 'Mizunagi rejected that change.' })
      await this.#readEq().catch(() => {})
    }
  }

  /** Loads a saved profile and drops unsaved changes. */
  async selectProfile(slot: number) {
    this.#edits.clear()
    await this.#write(Op.selectProfile, 'Mizunagi could not switch profiles. Try again.', [slot])
  }

  /** Resolves to false when the profile was not saved. */
  save() {
    return this.#write(Op.saveProfile, 'Mizunagi could not save the profile. Try again.')
  }

  setStartup(slot: number) {
    return this.#write(Op.setStartup, 'Mizunagi could not change the startup profile. Try again.', [slot])
  }

  async #write(op: number, failure: string, rest?: number[]): Promise<boolean> {
    await this.#flushing
    if (!this.#snapshot.eq || this.#snapshot.saving) return false
    this.#set({ saving: true, notice: null })
    let notice = null
    try {
      for (let attempt = 0; ; attempt++) {
        try {
          await this.#command(op, versioned(this.#snapshot.eq.version, rest))
          break
        } catch (error) {
          if (attempt === 10 || !failedWith(error, Status.busy)) throw error
          await sleep(10)
        }
      }
    } catch (error) {
      notice = failedWith(error, Status.storageBusy)
        ? 'Profile storage is full. Stop playback for a moment, then save again.'
        : failure
    }
    if (!this.#device) return false
    await this.#readEq().catch(() => {})
    this.#set({ saving: false, notice })
    return notice === null
  }
}
