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
