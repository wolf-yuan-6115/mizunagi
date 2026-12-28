import type { Playback } from './protocol'

// Mirrors firmware/src/controls/controls.cpp. Channels run from 0 to 1.
export const LEDS = 10
export type Rgb = readonly [number, number, number]

const GREEN: Rgb = [0, 1, 0]
const RED: Rgb = [1, 0, 0]
const WHITE: Rgb = [1, 1, 1]
const TEAL: Rgb = [0, 45 / 51, 26 / 51]
const SEA_GLASS: readonly Rgb[] = [
  TEAL, TEAL, TEAL, TEAL, TEAL, TEAL,
  [2 / 51, 47 / 51, 34 / 51],
  [6 / 51, 48 / 51, 43 / 51],
  [16 / 51, 49 / 51, 1],
  [32 / 51, 1, 1],
]

const OVERLAY_MS = 1500
const OVERLAY_FADE_MS = 100
const IDLE_BLINK_MS = 120_000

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
  bar(percent, (led) => SEA_GLASS[led], brightness)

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

  update(now: number, playback: Playback | null, peak: number): Rgb[] {
    if (!playback) {
      this.#attenuation = null
      this.#state = ''
      return bar(0, () => WHITE)
    }
    const { streaming, muted, attenuation } = playback
    const state = streaming ? (muted ? 'muted' : 'live') : 'idle'
    if (state !== this.#state) {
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

    const age = now - this.#overlayAt
    if (age < OVERLAY_MS) return volumeBar(percent)
    return meterBar(meterPercent(peak), Math.min(1, (age - OVERLAY_MS) / OVERLAY_FADE_MS))
  }
}
