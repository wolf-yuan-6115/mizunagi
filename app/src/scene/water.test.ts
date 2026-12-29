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
import { MAX_RINGS, Water } from './water'

const run = (water: Water, target: Float32Array, seconds: number, fps: number) => {
  for (let i = 0; i < seconds * fps; i++) water.step(target, 1 / fps)
}
const error = (water: Water, target: Float32Array) => Math.max(...water.height.map((h, i) => Math.abs(h - target[i])))

it('settles on the target within a second, at any frame rate', () => {
  for (const fps of [30, 60, 144, 240]) {
    const water = new Water(256)
    const target = Float32Array.from({ length: 256 }, (_, i) => 0.5 + 0.3 * Math.exp(-(((i - 90) / 12) ** 2)))
    water.dent(0.4)
    run(water, target, 1, fps)
    expect(error(water, target)).toBeLessThan(0.002)
  }
})

it('stays bounded after a long frame and a burst of dents', () => {
  const water = new Water(256)
  const target = new Float32Array(256).fill(0.5)
  for (let i = 0; i < 40; i++) {
    water.dent(i / 40)
    water.step(target, 3)
  }
  expect(error(water, target)).toBeLessThan(0.5)
})

it('keeps a few rings and drops them when they fade', () => {
  const water = new Water(8)
  for (let i = 0; i < 20; i++) water.ring(i, 0)
  expect(water.rings).toHaveLength(MAX_RINGS)
  run(water, new Float32Array(8), 1.2, 60)
  expect(water.rings).toHaveLength(0)
})

it('barely overshoots when the response changes', () => {
  const water = new Water(256)
  const target = new Float32Array(256).fill(0.3)
  let highest = 0
  for (let i = 0; i < 60; i++) {
    water.step(target, 1 / 60)
    highest = Math.max(highest, ...water.height)
  }
  expect(highest).toBeLessThan(0.3 * 1.12)
})

it('dents wider than the puck that lands', () => {
  const water = new Water(256, 0.5)
  const target = new Float32Array(256).fill(0.5)
  water.dent(0.5)
  let beside = 0
  for (let i = 0; i < 60; i++) {
    water.step(target, 1 / 60)
    // 6 mm from the middle of a 200 mm graph that is 104 mm high
    beside = Math.max(beside, Math.abs(water.height[Math.round(255 * 0.53)] - 0.5) * 104)
  }
  expect(beside).toBeGreaterThan(1.5)
  expect(beside).toBeLessThan(4)
})
