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

import { RoundedBox } from '@react-three/drei'
import { useFrame } from '@react-three/fiber'
import { useMemo, useRef } from 'react'
import { CatmullRomCurve3, type Group, type Mesh, type MeshStandardMaterial, Vector3 } from 'three'
import { approach } from './motion'

const OUT = 26 // Distance in mm from which a plug slides in

type Point = [x: number, y: number, z: number]

/** Points on an arc that starts at `x` along the plug and turns by `degrees`, while the cable sinks by `drop` onto the desk. */
const bend = (x: number, radius: number, degrees: number, drop: number) =>
  Array.from({ length: 10 }, (_, i): Point => {
    const t = i / 9
    const angle = (t * degrees * Math.PI) / 180
    return [x + radius * Math.sin(angle), drop * t * t * (3 - 2 * t), radius * (1 - Math.cos(angle))]
  })

const PLUGS: Record<'usb' | 'jack', { position: Point; turn: number; path: Point[]; radius: number }> = {
  // Port centers on the outer face of each chamfer, from case/builder/build_case.py.
  usb: {
    position: [36.03, 3.2, -16.69],
    turn: Math.PI / 4,
    // Straight out of the plug, around to the front in one even bend that clears the graph, then off the desk.
    path: [[15, 0, 0], [19, 0, 0], ...bend(22, 18, 135, -5.7), [-6, -5.7, 78], [-53, -5.7, 126], [-129, -5.7, 177], [-228, -5.7, 262]],
    radius: 1.9,
  },
  jack: {
    position: [-36.84, 4.1, 12.43],
    turn: (Math.PI * 5) / 4,
    path: [[17, 0, 0], [28, -1, 0], [46, -6.6, -4], [80, -7, -20], [130, -7, -24], [320, -7, 60]],
    radius: 1.5,
  },
}

/** A plug and its cable. It slides in when connected and is hidden otherwise. */
export function Cable({ kind, connected }: { kind: keyof typeof PLUGS; connected: boolean }) {
  const { position, turn, path, radius } = PLUGS[kind]
  const curve = useMemo(() => new CatmullRomCurve3(path.map((point) => new Vector3(...point))), [path])
  const group = useRef<Group>(null)
  const travel = useRef(0)

  useFrame((_, delta) => {
    if (!group.current) return
    const target = Number(connected)
    travel.current = approach(travel.current, target, 7, delta)
    if (Math.abs(travel.current - target) < 0.001) travel.current = target
    const t = travel.current
    group.current.visible = t > 0
    group.current.position.x = (1 - t) * OUT
    group.current.traverse((object) => {
      if (!('isMesh' in object)) return
      const mesh = object as Mesh
      const material = mesh.material as MeshStandardMaterial
      material.opacity = t
      material.transparent = t < 1
      mesh.castShadow = t > 0.5
    })
  })

  return (
    <group position={position} rotation-y={turn}>
      <group ref={group} visible={false}>
        {kind === 'usb' ? (
          <RoundedBox args={[19, 6.6, 12.2]} radius={2.4} smoothness={6} position={[6, 0, 0]}>
            <meshStandardMaterial color="#17181a" roughness={0.55} />
          </RoundedBox>
        ) : (
          <>
            <mesh position={[0.4, 0, 0]} rotation-z={Math.PI / 2}>
              <cylinderGeometry args={[2.9, 2.9, 1.4, 32]} />
              <meshStandardMaterial color="#b08d4f" roughness={0.3} metalness={0.9} />
            </mesh>
            <mesh position={[8, 0, 0]} rotation-z={Math.PI / 2}>
              <cylinderGeometry args={[3.4, 3.7, 14, 32]} />
              <meshStandardMaterial color="#17181a" roughness={0.45} />
            </mesh>
          </>
        )}
        <mesh position={[19, 0, 0]} rotation-z={-Math.PI / 2}>
          <cylinderGeometry args={[radius + 0.15, radius + 1.1, 9, 24]} />
          <meshStandardMaterial color="#141517" roughness={0.7} />
        </mesh>
        <mesh>
          <tubeGeometry args={[curve, 200, radius, 16]} />
          <meshStandardMaterial color="#1b1c1e" roughness={0.75} />
        </mesh>
      </group>
    </group>
  )
}
