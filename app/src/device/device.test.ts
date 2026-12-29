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

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { Mizunagi } from './device'
import { type FakeHid, fakeHid } from './fake'
import { FLAT_BAND, Op, Page, SPECTRUM_BANDS, Status } from './protocol'

let hid: HID & FakeHid
let mizunagi: Mizunagi
const snapshot = () => mizunagi.snapshot()
const board = () => hid.device
const settle = (ms = 100) => vi.advanceTimersByTimeAsync(ms)

beforeEach(async () => {
  vi.useFakeTimers()
  hid = fakeHid()
  mizunagi = new Mizunagi(hid)
  void mizunagi.connect()
  await settle()
})

afterEach(() => {
  hid.unplug()
  vi.useRealTimers()
})

describe('connection', () => {
  it('reads the device after opening it', () => {
    expect(snapshot()).toMatchObject({
      phase: 'open',
      build: 'simulated board',
      playback: { rate: 384000, streaming: true, plugged: true, attenuation: 37 },
      eq: { active: 1, startup: 1, dirty: false },
    })
    expect(snapshot().profile?.bands).toHaveLength(10)
  })

  it('resets when unplugged and reconnects when plugged back in', async () => {
    hid.unplug()
    expect(snapshot()).toMatchObject({ phase: 'closed', playback: null, notice: null })
    hid.dispatchEvent(new Event('connect'))
    await settle()
    expect(snapshot().phase).toBe('open')
  })

  it('explains a blocked device', async () => {
    hid.unplug()
    vi.spyOn(board(), 'open').mockRejectedValueOnce(new Error('NotAllowedError'))
    await mizunagi.connect()
    expect(snapshot()).toMatchObject({ phase: 'closed', notice: expect.stringContaining('udev') })
  })

  it('follows volume and mute changes made on the device', async () => {
    board().attenuation = 60
    board().muted = true
    await settle(400)
    expect(snapshot().playback).toMatchObject({ attenuation: 60, muted: true })
  })
})

describe('bit depth', () => {
  const playback = () => snapshot().playback

  it('follows format changes at the same sample rate', async () => {
    for (const bitDepth of [16, 24, 32]) {
      board().bitDepth = bitDepth
      board().session++
      await settle(400)
      expect(playback()).toMatchObject({ bitDepth, rate: 384000 })
    }
  })

  it('is empty while nothing plays', async () => {
    board().bitDepth = 24
    board().streaming = false
    await settle(400)
    expect(playback()).toMatchObject({ bitDepth: null, streaming: false })
    board().streaming = true
    await settle(400)
    expect(playback()?.bitDepth).toBe(24)
  })

  it('is 32 on firmware that does not report it', async () => {
    board().bitDepth = null
    await settle(400)
    expect(playback()?.bitDepth).toBe(32)
    board().streaming = false
    await settle(400)
    expect(playback()?.bitDepth).toBeNull()
  })
})

describe('meters', () => {
  it('keeps receiving frames past the subscription timeout', async () => {
    await settle(5000)
    mizunagi.live.spectrum = null
    mizunagi.live.peak = 0
    await settle(100)
    expect(mizunagi.live.spectrum).toHaveLength(SPECTRUM_BANDS)
    expect(mizunagi.live.peak).toBeGreaterThan(0)
  })

  it('subscribes again after losing the session', async () => {
    board().reject.set(Op.ping, Status.expired)
    await settle(700)
    expect(board().reject.size).toBe(0)
    await settle(1500)
    expect(mizunagi.live.spectrum).not.toBeNull()
  })

  it('frees the meters while the page is hidden', async () => {
    mizunagi.setHidden(true)
    await settle(1000)
    expect(mizunagi.live.spectrum).toBeNull()
    mizunagi.setHidden(false)
    await settle(500)
    expect(mizunagi.live.spectrum).not.toBeNull()
  })

  it('clears levels when playback stops', async () => {
    await settle(500)
    board().streaming = false
    await settle(500)
    expect(mizunagi.live).toMatchObject({ peak: 0, spectrum: null })
  })

  const firstLed = () => Array.from(mizunagi.live.leds!.subarray(0, 3))

  it('receives the LED frame while playing, muted and idle', async () => {
    await settle(500)
    expect(mizunagi.live.leds).toHaveLength(30)
    expect(firstLed()).toEqual([0, 51, 12])
    board().muted = true
    await settle(400)
    expect(firstLed()).toEqual([0, 51, 0])
    board().streaming = false
    await settle(400)
    expect(firstLed()).toEqual([51, 51, 51])
  })

  it('has no LED frame from older firmware or without a session', async () => {
    await settle(500)
    mizunagi.setHidden(true)
    expect(mizunagi.live.leds).toBeNull()
    board().reportsLeds = false
    mizunagi.setHidden(false)
    await settle(500)
    expect(mizunagi.live.peak).toBeGreaterThan(0)
    expect(mizunagi.live.leds).toBeNull()
  })
})

describe('diagnostics', () => {
  const pages = () => board().pages.filter((page) => page !== Page.playback)

  it('reads them only while someone watches', async () => {
    await settle(1000)
    expect(pages()).toEqual([])
    mizunagi.watch(true)
    board().counters.underruns = 3
    board().temperature = -4.5
    await settle(500)
    expect(snapshot().diagnostics).toMatchObject({
      counters: { underruns: 3, overruns: 0, resets: 2 },
      timing: { capacity: 2048, refill: 61200, stack: 5216 },
      temperature: -4.5,
      dac: 'ES9018K2M V',
      measuredRate: 384003,
    })
    mizunagi.watch(false)
    await settle(500)
    board().pages = []
    await settle(1000)
    expect(pages()).toEqual([])
  })

  it('reads the DAC once per playback session', async () => {
    mizunagi.watch(true)
    await settle(10_000)
    expect(pages().filter((page) => page === Page.lock)).toHaveLength(1)
    expect(pages().filter((page) => page === Page.temperature).length).toBeGreaterThan(3)
    board().session++
    await settle(3000)
    expect(pages().filter((page) => page === Page.lock)).toHaveLength(2)
  })

  it('has no measured rate while nothing plays', async () => {
    board().streaming = false
    mizunagi.watch(true)
    await settle(3000)
    expect(snapshot()).toMatchObject({ phase: 'open', diagnostics: { dac: null, measuredRate: null, temperature: 47.3 } })
    expect(pages()).not.toContain(Page.lock)
  })
})

describe('EQ', () => {
  it('applies the last value of a drag and skips the ones in between', async () => {
    board().handled = []
    for (let gain = 0; gain <= 6; gain += 0.1) mizunagi.setBand(2, { enabled: true, gain, hz: 200 })
    await settle()
    expect(board().working.bands[2]).toMatchObject({ enabled: true, gain: 6, hz: 200 })
    expect(board().handled.filter((op) => op === Op.preview).length).toBeLessThan(4)
    expect(snapshot().eq).toMatchObject({ dirty: true, preamp: -6 })
  })

  it('keeps edits to different bands made while the device is busy', async () => {
    for (let i = 0; i < 10; i++) mizunagi.setBand(i, { enabled: true, gain: -i })
    mizunagi.setPreamp(-3)
    await settle(400)
    expect(board().working.bands.map((band) => band.gain)).toEqual([0, -1, -2, -3, -4, -5, -6, -7, -8, -9])
    expect(board().working.preamp).toBe(-3)
  })

  it('sends an edit made while the previous one is being read back', async () => {
    const send = board().sendFeatureReport.bind(board())
    vi.spyOn(board(), 'sendFeatureReport').mockImplementation(async (id, body) => {
      const op = (body as Uint8Array)[1]
      if (op === Op.readProfile && snapshot().profile?.bands[0].gain === 1) mizunagi.setBand(0, { gain: 2 })
      return send(id, body)
    })
    mizunagi.setBand(0, { gain: 1 })
    await settle()
    expect(board().working.bands[0].gain).toBe(2)
    expect(snapshot().profile?.bands[0].gain).toBe(2)
  })

  it('applies an edit on top of a change from another client', async () => {
    board().working.bands[0].gain = 4
    board().version += 5
    mizunagi.setBand(1, { gain: 2 })
    await settle()
    expect(board().working.bands.slice(0, 2).map((band) => band.gain)).toEqual([4, 2])
    expect(snapshot().profile?.bands[0].gain).toBe(4)
  })

  it('keeps every band legal when its type changes', async () => {
    mizunagi.setBand(0, { q: 8, gain: 20, hz: 5 })
    expect(snapshot().profile?.bands[0]).toMatchObject({ q: 8, gain: 12, hz: 20 })
    mizunagi.setBand(0, { type: 'lowShelf' })
    expect(snapshot().profile?.bands[0].q).toBe(1)
    mizunagi.setBand(0, { type: 'notch' })
    expect(snapshot().profile?.bands[0].gain).toBe(0)
    await settle()
    expect(snapshot().notice).toBeNull()
  })

  it('replaces the whole profile and leaves it unsaved', async () => {
    mizunagi.setBand(7, { enabled: true, gain: 9 })
    await settle()
    const band = { type: 'peak', enabled: true, hz: 105, q: 0.7, gain: -2.6 } as const
    const bands = Array.from({ length: 10 }, (_, i) => (i === 0 ? band : FLAT_BAND))
    mizunagi.applyProfile({ preamp: -3, bands })
    await settle(1000)
    expect(board().working).toEqual({ preamp: -3, bands })
    expect(snapshot()).toMatchObject({ profile: { preamp: -3, bands }, eq: { preamp: -3, dirty: true }, notice: null })
  })

  it('restores the device state after a rejected edit', async () => {
    board().reject.set(Op.preview, Status.invalid)
    mizunagi.setBand(0, { gain: 5 })
    await settle()
    expect(snapshot().profile?.bands[0].gain).toBe(0)
    expect(snapshot().notice).not.toBeNull()
  })

  it('saves pending edits and loads them back', async () => {
    mizunagi.setBand(0, { enabled: true, gain: 3 })
    const saved = mizunagi.save()
    await settle()
    expect(await saved).toBe(true)
    expect(snapshot().eq?.dirty).toBe(false)
    void mizunagi.selectProfile(2)
    await settle()
    expect(snapshot()).toMatchObject({ eq: { active: 2 }, profile: { bands: { 0: { gain: 0 } } } })
    void mizunagi.selectProfile(1)
    await settle()
    expect(snapshot().profile?.bands[0].gain).toBe(3)
  })

  it('keeps unsaved edits when storage is full', async () => {
    board().reject.set(Op.saveProfile, Status.storageBusy)
    mizunagi.setBand(0, { gain: 3 })
    const saved = mizunagi.save()
    await settle()
    expect(await saved).toBe(false)
    expect(snapshot()).toMatchObject({ saving: false, eq: { dirty: true }, notice: expect.stringContaining('full') })
  })
})
