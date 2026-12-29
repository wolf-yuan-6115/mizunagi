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

import { Environment, Lightformer } from '@react-three/drei'
import { Canvas } from '@react-three/fiber'
import { Suspense } from 'react'
import type { Mizunagi, Snapshot } from '../device/device'
import { Cable } from './Cable'
import { Case } from './Case'
import { FOV, Framing, type View } from './Framing'
import { Key, Keys } from './Key'
import { KEYS } from './keys'
import { Callouts } from './Parts'
import { Spectrum } from './Spectrum'

const DESK = -4.4

export function Scene({ mizunagi, snapshot, view, focused, onView, selected, onSelect, saves }: {
  mizunagi: Mizunagi
  snapshot: Snapshot
  view: View
  /** Key or band whose button in the page has keyboard focus. */
  focused: View | number | null
  onView: (view: View) => void
  selected: number | null
  onSelect: (band: number | null) => void
  /** Number of saves so far. Each one sends a ring across the graph. */
  saves: number
}) {
  const { phase, playback, profile } = snapshot
  const open = phase === 'open'

  return (
    <Canvas
      flat
      shadows="percentage"
      dpr={[1, 2]}
      // Idle scenes only redraw when something changes.
      frameloop={open ? 'always' : 'demand'}
      camera={{ fov: FOV, near: 20, far: 3000 }}
    >
      <Framing view={view} />
      {view === 'status' && <Callouts />}
      <directionalLight
        position={[-110, 190, -90]}
        intensity={2.7}
        color="#fff8f0"
        castShadow
        shadow-mapSize={[2048, 2048]}
        shadow-radius={6}
        shadow-bias={-0.002}
        shadow-normalBias={1}
        shadow-camera-left={-170}
        shadow-camera-right={170}
        shadow-camera-top={170}
        shadow-camera-bottom={-170}
        shadow-camera-far={500}
      />
      <Environment resolution={128} environmentIntensity={0.8}>
        <Lightformer intensity={1.4} position={[-3, 4, -5]} scale={[8, 3, 1]} />
        <Lightformer intensity={1.3} position={[-4, 1.5, 5]} scale={[8, 4, 1]} color="#e6ecf6" />
        <Lightformer intensity={0.7} position={[6, 2, 3]} scale={[5, 5, 1]} color="#cfdcf0" />
        <Lightformer intensity={0.5} position={[0, 6, 0]} rotation-x={Math.PI / 2} scale={[12, 12, 1]} />
      </Environment>
      <mesh rotation-x={-Math.PI / 2} position-y={DESK} receiveShadow>
        <planeGeometry args={[1600, 1600]} />
        <shadowMaterial opacity={0.5} />
      </mesh>
      <Suspense fallback={null}>
        <Case mizunagi={mizunagi} open={view === 'status'} />
        <Cable kind="usb" connected={open} />
        <Cable kind="jack" connected={open && (playback?.plugged ?? false)} />
      </Suspense>
      {open && (
        <Keys position={[0, DESK, 42]}>
          {KEYS.map((key) => (
            <Key
              key={key.view}
              {...key}
              focused={focused === key.view}
              pressed={view === key.view}
              onPress={() => onView(view === key.view ? 'overview' : key.view)}
            />
          ))}
        </Keys>
      )}
      {open && profile && (
        // Lies on the desk and runs away from the rear edge of the case.
        <group position={[0, DESK + 0.1, -42]} rotation-x={-Math.PI / 2}>
          <Spectrum
            mizunagi={mizunagi}
            shown={view !== 'status'}
            editing={view === 'eq'}
            profile={profile}
            rate={playback?.rate || 48000}
            selected={selected}
            focused={typeof focused === 'number' ? focused : null}
            onSelect={onSelect}
            saves={saves}
          />
        </group>
      )}
    </Canvas>
  )
}
