import { expect, it } from 'vitest'
import { detentGain, isUsed, openHz } from './bands'
import { FLAT_BAND } from './protocol'

it('treats a band with kept settings as used even when it is off', () => {
  expect(isUsed(FLAT_BAND)).toBe(false)
  expect(isUsed({ ...FLAT_BAND, enabled: true })).toBe(true)
  expect(isUsed({ ...FLAT_BAND, gain: 3 })).toBe(true)
})

it('spreads new bands so none lands on another', () => {
  const bands = Array.from({ length: 10 }, () => FLAT_BAND)
  for (let i = 0; i < 10; i++) bands[i] = { ...FLAT_BAND, enabled: true, hz: openHz(bands) }
  expect(new Set(bands.map((band) => band.hz)).size).toBe(10)
  expect(bands.every((band) => isUsed({ ...band, enabled: false }))).toBe(true)
})

it('catches a drag at zero gain', () => {
  expect(detentGain(0.3)).toBe(0)
  expect(detentGain(-0.3)).toBe(0)
  expect(detentGain(0.44)).toBe(0.4)
  expect(detentGain(-5.26)).toBe(-5.3)
})
