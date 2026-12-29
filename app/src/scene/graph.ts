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

import { axisToHz, hzToAxis } from '../device/eq'
import { type Band, type Filter, hasGain, isShelf } from '../device/protocol'

// The graph lies on the desk. Points are in mm from the middle of its near edge.
export const WIDTH = 200
export const HEIGHT = 104
const RANGE_DB = 16 // EQ gain at the near and far edges

export const ACCENT = '#6cb4ff'
export const BAND = '#3d84ff'

export interface Point {
  x: number
  y: number
}

export const hzToX = (hz: number) => WIDTH * (hzToAxis(hz) - 0.5)
export const gainToY = (gain: number) => HEIGHT * (0.5 + gain / (2 * RANGE_DB))

// A shelf has half its gain at the set frequency, so its puck sits on the curve there.
const gainScale = (type: Filter) => (isShelf(type) ? 2 : 1)

export const bandPoint = (band: Band): Point => ({
  x: hzToX(band.hz),
  y: gainToY(band.gain / gainScale(band.type)),
})

export function bandAt({ x, y }: Point, type: Filter = 'peak') {
  const axis = Math.min(1, Math.max(0, x / WIDTH + 0.5))
  const gain = hasGain(type) ? (y / HEIGHT - 0.5) * 2 * RANGE_DB * gainScale(type) : 0
  return { axis, hz: axisToHz(axis), gain }
}

export const onGraph = ({ x, y }: Point) => Math.abs(x) < WIDTH / 2 + 7 && y > -4 && y < HEIGHT + 7
