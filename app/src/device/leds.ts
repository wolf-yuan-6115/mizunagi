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

import type { Playback } from './protocol'

// Mirrors firmware/src/controls/controls.cpp. Channels run from 0 to 1.
export const LEDS = 10
export type Rgb = readonly [number, number, number]

const GREEN: Rgb = [0, 1, 0]
const RED: Rgb = [1, 0, 0]
const WHITE: Rgb = [1, 1, 1]
const JADE: Rgb = [0, 1, 22 / 51]
const BLUE: Rgb = [0, 13 / 51, 1]
const HOT_PINK: Rgb = [1, 0, 26 / 51]
const AURORA = [JADE, JADE, JADE, JADE, JADE, BLUE, BLUE, BLUE, HOT_PINK, HOT_PINK] as const

const OVERLAY_MS = 1500
const OVERLAY_FADE_MS = 100
const IDLE_BLINK_MS = 120_000
const ATTACK_MS = 20
const RELEASE_MS = 40

/** Linux mixer percentage of a DAC attenuation code. */
export const volumePercent = (attenuation: number) => Math.round(100 * 10 ** (-attenuation / 120))

/** Percent of the meter lit by a peak level in dBFS. */
export const meterPercent = (dbfs: number) => (dbfs <= -120 ? 0 : Math.min(100, Math.round(100 * 10 ** (dbfs / 60))))

function bar(percent: number, color: (led: number) => Rgb, brightness = 1): Rgb[] {
  return Array.from({ length: LEDS }, (_, led) => {
    const level = Math.min(1, Math.max(0, percent / 10 - led)) * brightness
    return color(led).map((channel) => channel * level) as unknown as Rgb
  })
}

export const meterBar = (percent: number, brightness = 1) =>
  bar(percent, (led) => AURORA[led], brightness)

export const volumeBar = (percent: number, brightness = 1) =>
  bar(percent, () => (percent >= 70 ? RED : GREEN), brightness)

/** Fades in for 200 ms, holds for 400 ms, fades out for 200 ms and rests for 700 ms. */
export function blink(elapsed: number) {
  const phase = elapsed % 1500
  return Math.max(0, Math.min(1, phase / 200, (800 - phase) / 200))
}

/**
 * The LED bar in VU mode. The protocol does not report the LED mode, so the
 * app always shows the meter, plus the states that apply to both modes.
 */
export class LedBar {
  #attenuation: number | null = null
  #overlayAt = -Infinity
  #blinkAt = 0
  #state = ''
  #meterAt = 0
  #level = 0

  update(now: number, playback: Playback | null, peak: number): Rgb[] {
    if (!playback) {
      this.#attenuation = null
      this.#state = ''
      return bar(0, () => WHITE)
    }
    const { streaming, muted, attenuation } = playback
    const state = streaming ? (muted ? 'muted' : 'live') : 'idle'
    const changed = state !== this.#state
    if (changed) {
      this.#state = state
      this.#blinkAt = now
      this.#overlayAt = -Infinity
    } else if (this.#attenuation !== null && this.#attenuation !== attenuation) {
      this.#overlayAt = now
    }
    this.#attenuation = attenuation

    const percent = volumePercent(attenuation)
    const elapsed = now - this.#blinkAt
    if (state === 'idle') return bar(percent, () => WHITE, elapsed < IDLE_BLINK_MS ? blink(elapsed) : 0)
    if (state === 'muted') return bar(percent, () => GREEN, blink(elapsed))

    // Apply the firmware's per-millisecond response over the elapsed animation time.
    const target = meterPercent(peak)
    const response = target > this.#level ? ATTACK_MS : RELEASE_MS
    const remaining = changed ? 0 : (1 - 1 / response) ** (now - this.#meterAt)
    this.#level = target + (this.#level - target) * remaining
    this.#meterAt = now

    const age = now - this.#overlayAt
    if (age < OVERLAY_MS) return volumeBar(percent)
    return meterBar(Math.round(this.#level), Math.min(1, (age - OVERLAY_MS) / OVERLAY_FADE_MS))
  }
}
