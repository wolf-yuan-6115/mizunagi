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

import { useFrame, useThree } from '@react-three/fiber'
import { useRef } from 'react'
import { MathUtils, type PerspectiveCamera, Vector3 } from 'three'
import { reducedMotion } from './motion'

export const FOV = 22
export const WIDE = 860 // Keep in sync with app.css
const PANEL = 340
const PACE = 7 // The camera settles in about a second.

export type View = 'closed' | 'overview' | 'eq' | 'status'

/** Camera direction in degrees, the point it looks at, and the area to fit in mm. */
const POSES = {
  closed: { polar: 48, azimuth: -22, x: 0, z: 6, width: 200, height: 150, panel: 0 },
  // The same area on a tall screen, seen from higher up to use the height.
  overviewNarrow: { polar: 30, azimuth: -14, x: 0, z: -44, width: 236, height: 220, panel: 0 },
  overview: { polar: 48, azimuth: -22, x: 4, z: -52, width: 250, height: 196, panel: 0 },
  // Straight down on the graph, with the LED bar still in view.
  eq: { polar: 0.5, azimuth: 0, x: -4, z: -74, width: 234, height: 174, panel: PANEL },
  // Narrow screens have the pucks above the graph and the panel below the scene.
  // Closer to the device, from the same side as the overview.
  status: { polar: 42, azimuth: -22, x: -8, z: 2, width: 156, height: 128, panel: PANEL },
  statusNarrow: { polar: 38, azimuth: -14, x: 0, z: 4, width: 124, height: 116, panel: 0 },
  eqNarrow: { polar: 0.5, azimuth: 0, x: -4, z: -84, width: 238, height: 204, panel: 0 },
}
type Pose = (typeof POSES)['eq']

/** Moves the camera between views. It can turn around on the way without a stop. */
export function Framing({ view }: { view: View }) {
  const camera = useThree((state) => state.camera) as PerspectiveCamera
  const size = useThree((state) => state.size)
  const pose = useRef<Pose>({ ...POSES[view] }).current
  const speed = useRef<Partial<Pose>>({}).current

  useFrame(({ invalidate }, delta) => {
    const target = POSES[view !== 'closed' && size.width < WIDE ? (`${view}Narrow` as const) : view]
    const time = Math.min(delta, 0.05)
    const decay = Math.exp(-PACE * time)
    for (const key of Object.keys(pose) as (keyof Pose)[]) {
      // Critically damped spring.
      const offset = pose[key] - target[key]
      const pull = ((speed[key] ?? 0) + PACE * offset) * time
      const next = (offset + pull) * decay
      speed[key] = ((speed[key] ?? 0) - PACE * pull) * decay
      const settled = reducedMotion.matches || (Math.abs(next) < 0.005 && Math.abs(speed[key]) < 0.05)
      if (settled) speed[key] = 0
      else invalidate()
      pose[key] = settled ? target[key] : target[key] + next
    }

    const { panel } = pose
    const tangent = 2 * Math.tan(MathUtils.degToRad(FOV / 2))
    const distance = Math.max(pose.height, (pose.width * size.height) / (size.width - panel)) / tangent
    const center = new Vector3(pose.x, 0, pose.z)
    camera.position
      .setFromSphericalCoords(distance, MathUtils.degToRad(pose.polar), MathUtils.degToRad(pose.azimuth))
      .add(center)
    camera.lookAt(center)
    camera.setViewOffset(size.width, size.height, panel / 2, 0, size.width, size.height)
  })
  return null
}
