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

import { Html, RoundedBox, useCursor } from '@react-three/drei'
import { useFrame, useThree } from '@react-three/fiber'
import { type RefObject, useEffect, useMemo, useRef, useState } from 'react'
import { CanvasTexture, type Group, LatheGeometry, type Mesh, type Ray, SRGBColorSpace, Vector2 } from 'three'
import { detentGain, isUsed, openHz } from '../device/bands'
import type { Mizunagi } from '../device/device'
import { type Band, type Filter, FILTERS, FLAT_BAND, hasGain, maxQ } from '../device/protocol'
import { FILTER_PATHS } from '../ui/FilterIcon'
import { formatGain, formatHz } from '../ui/format'
import { ACCENT, bandAt, bandPoint, onGraph, type Point } from './graph'
import { WIDE } from './Framing'
import { approach, reducedMotion } from './motion'
import type { Water } from './water'

const RADIUS = 4
const HALF = 1.5 // Half of the thickness
const BEVEL = 0.7
const CLICK_PX = 5

const half = (() => {
  const corner = Array.from({ length: 7 }, (_, i) => {
    const angle = (i / 6) * (Math.PI / 2)
    return new Vector2(RADIUS - BEVEL + Math.sin(angle) * BEVEL, HALF - BEVEL + Math.cos(angle) * BEVEL)
  })
  // Lathe normals face outward when the profile runs from the bottom up.
  return new LatheGeometry([new Vector2(RADIUS, 0), ...corner.reverse(), new Vector2(0, HALF)], 48)
})()

const icons = Object.fromEntries(
  FILTERS.map((type) => {
    const canvas = document.createElement('canvas')
    canvas.width = 192
    canvas.height = 128
    const context = canvas.getContext('2d')!
    context.scale(8, 8)
    context.strokeStyle = '#fff'
    context.lineWidth = 2
    context.lineCap = context.lineJoin = 'round'
    context.stroke(new Path2D(FILTER_PATHS[type]))
    const texture = new CanvasTexture(canvas)
    texture.colorSpace = SRGBColorSpace
    texture.anisotropy = 8
    return [type, texture]
  }),
) as Record<Filter, CanvasTexture>

/** Where the free pucks wait: beside the case, or above the graph on narrow screens. */
const TRAYS = {
  wide: { x: -80, y: -19, columns: 5, scale: 1 },
  narrow: { x: -4, y: 136, columns: 10, scale: 1.9 },
}
const PITCH = 10.5

type Tray = (typeof TRAYS)['wide']

function slot({ x, y, columns, scale }: Tray, index: number): Point {
  const rows = 10 / columns
  return {
    x: x + ((index % columns) - (columns - 1) / 2) * PITCH * scale,
    y: y - (Math.floor(index / columns) - (rows - 1) / 2) * PITCH * scale,
  }
}

/** The device has ten filters, so there are ten pucks. Those on the graph shape the sound. */
export function Pucks({ mizunagi, bands, shown, water, toPlane, selected, focused, onHover, onSelect }: {
  mizunagi: Mizunagi
  bands: Band[]
  shown: boolean
  water: Water
  toPlane: (ray: Ray) => Point | null
  selected: number | null
  focused: number | null
  onHover: (band: number | null) => void
  onSelect: (band: number | null) => void
}) {
  const narrow = useThree((state) => state.size.width < WIDE)
  const tray = narrow ? TRAYS.narrow : TRAYS.wide
  const plate = useRef<Group>(null)
  const plateScale = useRef(0)
  const canvas = useThree((state) => state.gl.domElement)

  // A finger on a puck moves the puck. Elsewhere it scrolls the page.
  useEffect(() => {
    const hold = (event: TouchEvent) => canvas.dataset.held && event.preventDefault()
    canvas.addEventListener('touchstart', hold, { passive: false })
    return () => canvas.removeEventListener('touchstart', hold)
  }, [canvas])

  useFrame((_, delta) => {
    if (!plate.current) return
    const scale = approach(plateScale.current, Number(shown), shown ? 9 : 14, delta)
    plateScale.current = scale
    plate.current.scale.setScalar(scale)
    plate.current.visible = scale > 0.02
  })

  return (
    <>
      <group ref={plate} position={[tray.x, tray.y, 0]} scale={0} visible={false}>
        <RoundedBox
          args={[(tray.columns * PITCH + 3) * tray.scale, ((10 / tray.columns) * PITCH + 3) * tray.scale, 1.6]}
          radius={0.7}
          receiveShadow
          castShadow
        >
          <meshStandardMaterial color="#1b1c1e" roughness={0.7} />
        </RoundedBox>
        {bands.map((_, index) => {
          const { x, y } = slot(tray, index)
          return (
            <mesh key={index} position={[x - tray.x, y - tray.y, 0.82]}>
              <circleGeometry args={[(RADIUS + 0.5) * tray.scale, 40]} />
              <meshBasicMaterial color="#101113" />
            </mesh>
          )
        })}
      </group>
      {bands.map((band, index) => (
        <Puck
          key={index}
          band={band}
          index={index}
          home={slot(tray, index)}
          size={tray.scale}
          tray={tray}
          plateScale={plateScale}
          shown={shown}
          water={water}
          toPlane={toPlane}
          selected={selected === index}
          focused={focused === index}
          onHover={onHover}
          onSelect={onSelect}
          wheel={!narrow}
          onPlace={(patch) => mizunagi.setBand(index, patch)}
          openHz={() => openHz(bands)}
        />
      ))}
    </>
  )
}

interface Grab {
  offset: Point
  at: Point
  enabled: boolean
  moved: boolean
  start: Point
}

function Puck({ band, index, home, size, tray, plateScale, shown, water, toPlane, selected, focused, wheel, onHover, onSelect, onPlace, openHz }: {
  band: Band
  index: number
  home: Point
  size: number
  tray: Point
  /** Free pucks shrink into the tray together with it. */
  plateScale: RefObject<number>
  shown: boolean
  water: Water
  toPlane: (ray: Ray) => Point | null
  selected: boolean
  focused: boolean
  /** The wheel sets Q. Off where it scrolls the page. */
  wheel: boolean
  onHover: (band: number | null) => void
  onSelect: (band: number | null) => void
  onPlace: (patch: Partial<Band>) => void
  openHz: () => number
}) {
  const canvas = useThree((state) => state.gl.domElement)
  const used = isUsed(band)
  const target = used ? bandPoint(band) : home
  const root = useRef<Group>(null)
  const body = useRef<Group>(null)
  const ring = useRef<Mesh>(null)
  const grab = useRef<Grab | null>(null)
  const motion = useRef({ ...home, rise: 0, hover: 0, flip: 0, show: 0, wait: 0, flying: false })
  const [hovered, setHovered] = useState(false)
  const [held, setHeld] = useState(false)
  useCursor(shown && (hovered || held), held ? 'grabbing' : 'grab')

  useFrame((_, delta) => {
    if (!root.current || !body.current || !ring.current) return
    const m = motion.current

    // Pucks come up one after another and leave together.
    m.wait = shown ? m.wait + delta : 0
    const plate = used ? 1 : plateScale.current
    const up = shown && (m.wait > 0.35 + index * 0.03 || reducedMotion.matches)
    if (shown || used) m.show = approach(m.show, Number(up), 14, delta)
    root.current.visible = m.show * plate > 0.02
    const turned = used && !band.enabled ? Math.PI : 0
    if (!shown && !root.current.visible) {
      Object.assign(m, { ...target, flip: turned, rise: 0, show: 0, flying: false })
    }

    const to = grab.current?.moved ? grab.current.at : target
    const distance = Math.hypot(to.x - m.x, to.y - m.y)
    const rate = grab.current ? 45 : distance > 12 ? 10 : 18
    m.x = approach(m.x, to.x, rate, delta)
    m.y = approach(m.y, to.y, rate, delta)

    // A disabled band lies on its dark side.
    m.flip = approach(m.flip, turned, 11, delta)
    m.rise = approach(m.rise, grab.current?.moved ? 5 : Math.min(7, distance * 0.16), 20, delta)
    m.hover = approach(m.hover, hovered || focused ? 0.9 : 0, 20, delta)
    const height = m.rise + Math.sin(m.flip) * RADIUS

    if (height > 2.2) m.flying = true
    else if (m.flying && height < 0.9) {
      m.flying = false
      if (shown && used && !reducedMotion.matches) {
        water.ring(m.x, m.y)
        if (band.enabled) water.dent(bandAt({ x: m.x, y: 0 }).axis)
      }
    }

    root.current.position.set(tray.x + (m.x - tray.x) * plate, tray.y + (m.y - tray.y) * plate, 0)
    root.current.scale.setScalar(Math.max(0.001, m.show * plate) * size)
    body.current.position.z = HALF + 0.1 + (height + m.hover) / size + (used ? 0 : 0.8)
    body.current.rotation.x = m.flip
    ring.current.visible = (selected || focused) && used
  })

  const release = () => {
    const { current } = grab
    grab.current = null
    delete canvas.dataset.held
    setHeld(false)
    if (!current) return
    if (!current.moved) {
      if (!used) onPlace({ ...FLAT_BAND, enabled: true, hz: openHz() })
      onSelect(index)
    } else if (!onGraph(current.at)) {
      onPlace(FLAT_BAND)
      onSelect(null)
    }
  }

  const drag = (point: Point) => {
    const { current } = grab
    if (!current) return
    current.at = { x: point.x + current.offset.x, y: point.y + current.offset.y }
    if (onGraph(current.at)) {
      const { hz, gain } = bandAt(current.at, band.type)
      onPlace({ hz, gain: detentGain(gain), enabled: current.enabled })
      if (!selected) onSelect(index)
    } else if (used && band.enabled) {
      onPlace({ enabled: false }) // Lifting a puck off the graph takes its filter out right away.
    }
  }

  return (
    <group ref={root} visible={false}>
      <mesh ref={ring} position-z={0.15} visible={false}>
        <ringGeometry args={[RADIUS + 0.7, RADIUS + 1.3, 48]} />
        <meshBasicMaterial color={ACCENT} />
      </mesh>
      <group ref={body}>
        <group rotation-x={Math.PI / 2}>
          <mesh geometry={half} castShadow receiveShadow>
            <meshStandardMaterial color="#cbc8c2" roughness={0.6} />
          </mesh>
          <mesh geometry={half} rotation-x={Math.PI} castShadow>
            <meshStandardMaterial color="#45464a" roughness={0.7} />
          </mesh>
        </group>
        <Icon type={band.type} color="#252628" z={HALF + 0.02} />
        <group rotation-x={Math.PI}>
          <Icon type={band.type} color="#a3a29e" z={HALF + 0.02} />
        </group>
      </group>
      <mesh
        position-z={HALF * 2 + 1}
        onPointerDown={(event) => {
          if (!shown || event.button !== 0) return
          event.stopPropagation()
          const point = toPlane(event.ray)
          if (!point) return
          ;(event.target as Element).setPointerCapture(event.pointerId)
          grab.current = {
            offset: { x: motion.current.x - point.x, y: motion.current.y - point.y },
            at: { x: motion.current.x, y: motion.current.y },
            enabled: used ? band.enabled : true,
            moved: false,
            start: { x: event.clientX, y: event.clientY },
          }
          canvas.dataset.held = 'true'
          setHeld(true)
        }}
        onPointerMove={(event) => {
          const { current } = grab
          if (!current) return
          event.stopPropagation()
          current.moved ||= Math.hypot(event.clientX - current.start.x, event.clientY - current.start.y) > CLICK_PX
          const point = current.moved && toPlane(event.ray)
          if (point) drag(point)
        }}
        onPointerUp={release}
        onPointerCancel={release}
        onDoubleClick={(event) => {
          event.stopPropagation()
          if (used) onPlace({ enabled: !band.enabled })
        }}
        onWheel={(event) => {
          if (!wheel || !shown || !used) return
          event.stopPropagation()
          const q = band.q * Math.exp(-event.deltaY / 500)
          onPlace({ q: Math.round(Math.min(maxQ(band.type), Math.max(0.1, q)) * 100) / 100 })
        }}
        onPointerOver={(event) => {
          event.stopPropagation()
          setHovered(true)
          onHover(index)
        }}
        onPointerOut={() => {
          setHovered(false)
          onHover(null)
        }}
      >
        <circleGeometry args={[RADIUS + 1.2, 24]} />
        <meshBasicMaterial transparent opacity={0} depthWrite={false} />
      </mesh>
      {shown && used && (held || hovered || focused) && (
        <Html position={[0, RADIUS + 5.5, 4]} center zIndexRange={[1, 0]} className="tag" aria-hidden>
          {formatHz(band.hz)}
          {hasGain(band.type) && <span>{formatGain(band.gain)}</span>}
        </Html>
      )}
    </group>
  )
}

function Icon({ type, color, z }: { type: Filter; color: string; z: number }) {
  return (
    <mesh position-z={z}>
      <planeGeometry args={[5.4, 3.6]} />
      <meshBasicMaterial map={icons[type]} color={color} transparent depthWrite={false} />
    </mesh>
  )
}

/** Creates a lookup from a pointer ray to a point on the graph. */
export function usePlane(plane: RefObject<Group | null>) {
  return useMemo(
    () =>
      (ray: Ray): Point | null => {
        if (!plane.current) return null
        const { origin, direction } = ray.clone().applyMatrix4(plane.current.matrixWorld.clone().invert())
        if (Math.abs(direction.z) < 1e-6) return null
        const t = -origin.z / direction.z
        return { x: origin.x + direction.x * t, y: origin.y + direction.y * t }
      },
    [plane],
  )
}
