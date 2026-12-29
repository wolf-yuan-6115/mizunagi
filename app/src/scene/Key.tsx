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

import { useCursor } from '@react-three/drei'
import { useFrame, useThree } from '@react-three/fiber'
import { type ReactNode, useMemo, useRef, useState } from 'react'
import { ExtrudeGeometry, type Group, Shape } from 'three'
import { WIDE } from './Framing'
import { ACCENT } from './graph'
import { Label } from './Label'
import { approach } from './motion'

const EM = 4.6
const DEPTH = 8
const RIM = 0.9

/** A flat rounded slab that stands on y = 0. */
function slab(width: number, depth: number, height: number, corner: number, bevel: number) {
  const x = width / 2 - corner
  const y = depth / 2 - corner
  const radius = corner - bevel
  const outline = new Shape()
    .absarc(x, y, radius, 0, Math.PI / 2)
    .absarc(-x, y, radius, Math.PI / 2, Math.PI)
    .absarc(-x, -y, radius, Math.PI, Math.PI * 1.5)
    .absarc(x, -y, radius, Math.PI * 1.5, Math.PI * 2)
  return new ExtrudeGeometry(outline, {
    depth: height - 2 * bevel,
    bevelSize: bevel,
    bevelThickness: bevel,
    bevelSegments: 4,
    curveSegments: 12,
  })
    .translate(0, 0, bevel)
    .rotateX(-Math.PI / 2)
}

const TOP = 1.4

/** Holds the tiles and enlarges them on small screens. */
export function Keys({ position, children }: { position: [number, number, number]; children: ReactNode }) {
  const narrow = useThree((state) => state.size.width < WIDE)
  return (
    <group position={position} scale={narrow ? 1.6 : 1}>
      {children}
    </group>
  )
}

/** A tile in a groove, like the choices in the panel. It lies on the desk and switches views. `focused` mirrors its button in the page. */
export function Key({ label, x, width, focused, pressed, onPress }: {
  label: string
  x: number
  width: number
  focused: boolean
  pressed: boolean
  onPress: () => void
}) {
  const [hovered, setHovered] = useState(false)
  const [held, setHeld] = useState(false)
  const cap = useRef<Group>(null)
  const [groove, tile] = useMemo(
    () => [slab(width + 2 * RIM, DEPTH + 2 * RIM, 0.8, 2.6, 0.2), slab(width, DEPTH, 1.4, 1.8, 0.35)],
    [width],
  )
  useCursor(hovered)

  const lit = hovered || focused || pressed
  useFrame((_, delta) => {
    if (!cap.current) return
    const lift = held || pressed ? 0.2 : hovered || focused ? 1.3 : 0.7
    cap.current.position.y = approach(cap.current.position.y, lift, 22, delta)
  })

  return (
    <group position-x={x}>
      <mesh geometry={groove} castShadow receiveShadow>
        <meshStandardMaterial color="#1b1c1e" roughness={0.8} />
      </mesh>
      <group ref={cap}>
        <mesh geometry={tile} castShadow receiveShadow>
          <meshStandardMaterial color={pressed ? '#cbc8c2' : lit ? '#5b5c60' : '#45464a'} roughness={0.7} />
        </mesh>
        <group position-y={TOP} rotation-x={-Math.PI / 2}>
          <Label text={label} height={EM} x={0} y={0} color={pressed ? '#252628' : focused ? ACCENT : '#e4e2dc'} />
        </group>
      </group>
      {/* Stays still and is larger than the tile, so it is easy to hit. */}
      <mesh
        position-y={TOP + 1.4}
        rotation-x={-Math.PI / 2}
        onClick={onPress}
        onPointerDown={() => setHeld(true)}
        onPointerUp={() => setHeld(false)}
        onPointerOver={() => setHovered(true)}
        onPointerOut={() => {
          setHovered(false)
          setHeld(false)
        }}
      >
        <planeGeometry args={[width + 4, DEPTH + 8]} />
        <meshBasicMaterial transparent opacity={0} depthWrite={false} />
      </mesh>
    </group>
  )
}
