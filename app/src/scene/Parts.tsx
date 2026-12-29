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

import { useFrame } from '@react-three/fiber'
import { useRef } from 'react'
import { Vector3 } from 'three'
import { LEDS } from '../device/protocol'
import { LED_PITCH, LED_X, LED_Z } from './Case'

/** A rectangle around each part that has values, in mm, from board/mizunagi.kicad_pcb. `y` is the top of the part. */
const rectangle = (x: number, y: number, z: number, width: number, depth: number, turn = 0) =>
  [[-1, -1], [1, -1], [1, 1], [-1, 1]].map(([i, j]) =>
    new Vector3((i * width) / 2, 0, (j * depth) / 2).applyAxisAngle(new Vector3(0, 1, 0), turn).add(new Vector3(x, y, z)),
  )

export const PARTS = {
  dac: { label: 'DAC', corners: rectangle(-2.7, 2.5, 14.2, 6.4, 6.4) },
  usb: { label: 'USB', corners: rectangle(32, 4.9, -12.6, 10.6, 9.4, -Math.PI / 4) },
  mcu: { label: 'MCU', corners: rectangle(7.5, 3.1, -3.4, 15, 15) },
  leds: {
    label: 'LEDs',
    corners: rectangle(LED_X + ((LEDS - 1) / 2) * LED_PITCH, 2.4, LED_Z, (LEDS - 1) * LED_PITCH + 4.2, 4.2),
  },
}
export type Part = keyof typeof PARTS
const NAMES = Object.keys(PARTS) as Part[]

/** ID of the values of a part in the page. */
export const calloutId = (part: Part) => `callout-${part}`

const marks: Partial<Record<Part, SVGGElement | null>> = {}

/** Drawn over the scene: an outline around each part, and a line to its values or its name on narrow screens. */
export function Outlines() {
  return (
    <svg className="outlines" aria-hidden="true">
      {NAMES.map((part) => (
        <g
          key={part}
          ref={(mark) => {
            marks[part] = mark
          }}
        >
          <polygon />
          <polyline />
          <text>{PARTS[part].label}</text>
        </g>
      ))}
    </svg>
  )
}

interface Point {
  x: number
  y: number
}

/** Where the line from a point to the middle of a shape meets its outline. */
function meet(from: Point, shape: Point[]): Point {
  const x = shape.reduce((sum, corner) => sum + corner.x, 0) / shape.length - from.x
  const y = shape.reduce((sum, corner) => sum + corner.y, 0) / shape.length - from.y
  let first = 1
  shape.forEach((a, i) => {
    const b = shape[(i + 1) % shape.length]
    const [ex, ey] = [b.x - a.x, b.y - a.y]
    const cross = x * ey - y * ex
    if (!cross) return
    const along = ((a.x - from.x) * ey - (a.y - from.y) * ex) / cross
    const across = ((a.x - from.x) * y - (a.y - from.y) * x) / cross
    if (along >= 0 && across >= 0 && across <= 1) first = Math.min(first, along)
  })
  return { x: from.x + x * first, y: from.y + y * first }
}

const ELBOW = 20

/** Keeps the outlines and lines on the parts while the camera moves. */
export function Callouts() {
  const point = useRef(new Vector3()).current

  useFrame(({ camera, size, gl }) => {
    const stage = gl.domElement.getBoundingClientRect()
    camera.updateMatrixWorld()
    for (const part of NAMES) {
      const [outline, line, label] = marks[part]?.children ?? []
      if (!outline) continue
      const corners = PARTS[part].corners.map((corner) => {
        point.copy(corner).project(camera)
        return { x: ((point.x + 1) / 2) * size.width, y: ((1 - point.y) / 2) * size.height }
      })
      const draw = (points: Point[]) => points.map(({ x, y }) => `${x.toFixed(1)},${y.toFixed(1)}`).join(' ')
      outline.setAttribute('points', draw(corners))
      label.setAttribute('x', String((corners[0].x + corners[1].x) / 2))
      label.setAttribute('y', String(Math.min(...corners.map(({ y }) => y)) - 5))

      const title = document.getElementById(calloutId(part))?.getBoundingClientRect()
      if (!title) {
        line.removeAttribute('points')
        continue
      }
      // The rule under the title runs on to the part.
      const y = title.bottom - stage.top - 0.5
      const right = title.left - stage.left > size.width / 2
      const start = (right ? title.left : title.right) - stage.left
      const elbow = { x: start + (right ? -ELBOW : ELBOW), y }
      line.setAttribute('points', draw([{ x: start, y }, elbow, meet(elbow, corners)]))
    }
  })
  return null
}
