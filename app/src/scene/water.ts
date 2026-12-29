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

const STEP = 1 / 240 // Seconds. The waves stay stable up to about 1.4 times this.
const TENSION = 170 ** 2 // Square of the wave speed in points per second
const PULL = 24 ** 2 // Square of the angular frequency around rest
const DRAG = 15
const RING_LIFE = 1.1
const FOLLOW = 28 // Rate at which the line moves to a new target, per second
const SWAY = 0.25 // Share of that movement that turns into waves
const DENT_WIDTH = 0.04

export const MAX_RINGS = 6

/** A line that behaves like a water surface. It ripples when disturbed and settles exactly on its target. */
export class Water {
  /** The line to draw: its level plus the waves on it. */
  readonly height: Float32Array
  /** Expanding rings as x and y in mm and age in seconds. `reach` scales the speed. */
  readonly rings: { x: number; y: number; age: number; reach: number }[] = []
  #level: Float32Array
  #wave: Float32Array
  #velocity: Float32Array
  #owed = 0

  constructor(points: number, level = 0) {
    this.height = new Float32Array(points).fill(level)
    this.#level = new Float32Array(points).fill(level)
    this.#wave = new Float32Array(points)
    this.#velocity = new Float32Array(points)
  }

  /** Dents the line at `at`, from 0 to 1. */
  dent(at: number, strength = 1.7) {
    const points = this.height.length
    for (let i = 0; i < points; i++) {
      const d = (i / (points - 1) - at) / DENT_WIDTH
      this.#velocity[i] -= strength * (1 - d * d) * Math.exp((-d * d) / 2)
    }
  }

  ring(x: number, y: number, reach = 1) {
    this.rings.push({ x, y, age: 0, reach })
    if (this.rings.length > MAX_RINGS) this.rings.shift()
  }

  /** Drops all motion, for reduced motion. */
  settle(target: Float32Array) {
    this.height.set(target)
    this.#level.set(target)
    this.#wave.fill(0)
    this.#velocity.fill(0)
    this.rings.length = 0
  }

  step(target: Float32Array, delta: number) {
    const wave = this.#wave
    const velocity = this.#velocity
    const last = wave.length - 1

    const share = 1 - Math.exp(-FOLLOW * delta)
    for (let i = 0; i <= last; i++) {
      const move = (target[i] - this.#level[i]) * share
      this.#level[i] += move
      wave[i] -= move * SWAY
    }

    // Whole steps only, with the rest left for the next frame. After a long pause there is nothing to catch up on.
    this.#owed = Math.min(this.#owed + delta, 12 * STEP)
    for (; this.#owed >= STEP; this.#owed -= STEP) {
      for (let i = 0; i <= last; i++) {
        const left = wave[Math.max(0, i - 1)]
        const right = wave[Math.min(last, i + 1)]
        velocity[i] += (TENSION * (left - 2 * wave[i] + right) - PULL * wave[i] - DRAG * velocity[i]) * STEP
      }
      for (let i = 0; i <= last; i++) wave[i] += velocity[i] * STEP
    }
    for (let i = 0; i <= last; i++) this.height[i] = this.#level[i] + wave[i]

    for (const ring of this.rings) ring.age += delta
    while (this.rings.length && this.rings[0].age > RING_LIFE) this.rings.shift()
  }
}
