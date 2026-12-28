import { expect, it } from 'vitest'
import { updateSpectrum } from './spectrumLevels'

it('tracks transients and releases within the same time at different render rates', () => {
  for (const fps of [30, 60, 120]) {
    const shown = new Float32Array(3)
    const levels = Uint8Array.of(240, 144, 40)
    for (let i = 0; i < fps / 30; i++) updateSpectrum(shown, levels, 1 / fps)
    expect(shown[0]).toBeCloseTo(0.9845, 3)
    expect(shown[1]).toBeCloseTo(0.49225, 3)
    expect(shown[2]).toBe(0)
    for (let i = 0; i < fps / 10; i++) updateSpectrum(shown, null, 1 / fps)
    expect(shown[0]).toBeCloseTo(0.107, 3)
  }
})
