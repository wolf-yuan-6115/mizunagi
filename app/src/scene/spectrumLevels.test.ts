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
