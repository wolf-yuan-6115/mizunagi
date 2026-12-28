import { decibels } from '../device/protocol'

const FLOOR_DB = -96
const ATTACK_MS = 8
const RELEASE_MS = 45

/** Follow the latest complete spectrum at the same speed on every display. */
export function updateSpectrum(shown: Float32Array, latest: Uint8Array | null, seconds: number) {
  const rise = Math.exp(-1000 * seconds / ATTACK_MS)
  const fall = Math.exp(-1000 * seconds / RELEASE_MS)
  for (let i = 0; i < shown.length; i++) {
    const level = latest ? Math.max(0, 1 - decibels(latest[i]) / FLOOR_DB) : 0
    shown[i] = level + (shown[i] - level) * (level > shown[i] ? rise : fall)
  }
}
