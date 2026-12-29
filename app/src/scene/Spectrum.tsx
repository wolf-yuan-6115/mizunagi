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
import { useEffect, useMemo, useRef } from 'react'
import { Color, DataTexture, FloatType, type Group, type Material, type Mesh, RedFormat, ShaderMaterial, Vector4 } from 'three'
import { detentGain, isUsed } from '../device/bands'
import type { Mizunagi } from '../device/device'
import { axisToHz, hzToAxis, response } from '../device/eq'
import { FLAT_BAND, MAX_GAIN, type Profile, SPECTRUM_BANDS } from '../device/protocol'
import { ACCENT, bandAt, gainToY, HEIGHT, hzToX, WIDTH } from './graph'
import { WIDE } from './Framing'
import { Label } from './Label'
import { approach, reducedMotion } from './motion'
import { Pucks, usePlane } from './Pucks'
import { updateSpectrum } from './spectrumLevels'
import { MAX_RINGS, Water } from './water'

const LABEL = 5.6
const LABEL_OPACITY = 0.6
const CURVE_POINTS = 256

const TICKS = [
  [100, '100'],
  [1000, '1k'],
  [10000, '10k'],
] as const

const yOf = (gain: number) => (gainToY(gain) / HEIGHT).toFixed(5)

const row = (length: number) => {
  const texture = new DataTexture(new Float32Array(length), length, 1, RedFormat, FloatType)
  texture.needsUpdate = true
  return texture
}

const vertexShader = /* glsl */ `
  varying vec2 vUv;
  void main() {
    vUv = uv;
    gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
  }
`

const fragmentShader = /* glsl */ `
  varying vec2 vUv;
  uniform sampler2D levels;
  uniform sampler2D curve;
  uniform vec3 accent;
  uniform float showCurve;
  uniform float reveal;
  uniform vec4 rings[${MAX_RINGS}];

  float sampleRow(sampler2D row, float position, int count) {
    float p = clamp(position, 0.0, float(count - 1));
    int i = int(p);
    float a = texelFetch(row, ivec2(i, 0), 0).r;
    float b = texelFetch(row, ivec2(min(i + 1, count - 1), 0), 0).r;
    return mix(a, b, p - float(i));
  }

  // Coverage of a line of constant screen width where f is zero.
  float stroke(float f, float width) {
    float pixels = abs(f) / max(length(vec2(dFdx(f), dFdy(f))), 1e-6);
    return 1.0 - smoothstep(width * 0.5 - 0.5, width * 0.5 + 0.5, pixels);
  }

  vec4 over(vec4 top, vec4 bottom) {
    float a = top.a + bottom.a * (1.0 - top.a);
    return vec4((top.rgb * top.a + bottom.rgb * bottom.a * (1.0 - top.a)) / max(a, 1e-5), a);
  }

  void main() {
    float level = sampleRow(levels, vUv.x * ${SPECTRUM_BANDS}.0 - 0.5, ${SPECTRUM_BANDS});
    float gain = sampleRow(curve, vUv.x * ${CURVE_POINTS - 1}.0, ${CURVE_POINTS});
    vec3 light = vec3(0.86, 0.85, 0.81);

    float grid = max(max(stroke(vUv.x - ${hzToAxis(100).toFixed(5)}, 1.0), stroke(vUv.x - ${hzToAxis(1000).toFixed(5)}, 1.0)),
                     stroke(vUv.x - ${hzToAxis(10000).toFixed(5)}, 1.0));
    vec4 color = vec4(light, grid * showCurve * 0.07);
    float gains = max(max(stroke(vUv.y - ${yOf(MAX_GAIN)}, 1.0), stroke(vUv.y - ${yOf(-MAX_GAIN)}, 1.0)), stroke(vUv.y - 0.5, 1.0));
    color = over(vec4(light, gains * showCurve * 0.12), color);

    float below = smoothstep(0.0, fwidth(vUv.y - level) + 1e-6, level - vUv.y);
    color = over(vec4(light, below * mix(0.04, 0.34, vUv.y)), color);
    color = over(vec4(light, stroke(vUv.y - level, 1.5) * 0.95), color);

    // Rings run out from where a puck lands, spaced like the ripples on the lid.
    vec2 spot = (vUv - vec2(0.5, 0.0)) * vec2(${WIDTH.toFixed(1)}, ${HEIGHT.toFixed(1)});
    float waves = 0.0;
    for (int i = 0; i < ${MAX_RINGS}; i++) {
      float age = rings[i].z;
      if (age < 0.0) continue;
      float behind = 62.0 * rings[i].w * age - distance(spot, rings[i].xy);
      float train = smoothstep(-3.0, 0.0, behind) * exp(-max(behind, 0.0) / 9.0);
      waves += train * (0.5 + 0.5 * cos(behind * 1.1220)) * exp(-age * 3.6);
    }
    color = over(vec4(accent, min(waves, 1.0) * 0.55), color);

    color = over(vec4(accent, stroke(vUv.y - gain, 2.5) * showCurve), color);
    color.a *= smoothstep(0.0, 0.12, reveal * 1.12 - vUv.y);
    // Dither the fill, which is dark enough to show bands.
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    color.a = clamp(color.a + (noise - 0.5) * 0.012 * step(0.001, color.a), 0.0, 1.0);
    gl_FragColor = color;
    #include <colorspace_fragment>
  }
`

export function Spectrum({ mizunagi, shown, editing, profile, rate, selected, focused, onSelect, saves }: {
  mizunagi: Mizunagi
  /** Runs out from the device, or back into it. */
  shown: boolean
  /** Shows the scales, the EQ curve and its pucks. */
  editing: boolean
  profile: Profile
  rate: number
  selected: number | null
  /** Band whose button in the page has keyboard focus. */
  focused: number | null
  onSelect: (band: number | null) => void
  saves: number
}) {
  const plane = useRef<Group>(null)
  const marks = useRef<Group>(null)
  const narrow = useThree((state) => state.size.width < WIDE)
  const label = narrow ? 10 : LABEL
  const toPlane = usePlane(plane)
  const { levels, curve, target, water, material } = useMemo(() => {
    const levels = row(SPECTRUM_BANDS)
    const curve = row(CURVE_POINTS)
    const water = new Water(CURVE_POINTS, 0.5)
    const material = new ShaderMaterial({
      vertexShader,
      fragmentShader,
      transparent: true,
      depthWrite: false,
      uniforms: {
        levels: { value: levels },
        curve: { value: curve },
        accent: { value: new Color(ACCENT) },
        showCurve: { value: 0 },
        reveal: { value: 0 },
        rings: { value: Array.from({ length: MAX_RINGS }, () => new Vector4()) },
      },
    })
    return { levels, curve, target: new Float32Array(CURVE_POINTS).fill(0.5), water, material }
  }, [])
  useEffect(
    () => () => {
      levels.dispose()
      curve.dispose()
      material.dispose()
    },
    [levels, curve, material],
  )

  useEffect(() => {
    for (let i = 0; i < CURVE_POINTS; i++) {
      target[i] = gainToY(response(profile.bands, axisToHz(i / (CURVE_POINTS - 1)), rate)) / HEIGHT
    }
  }, [target, profile.bands, rate])

  // A save runs out from the device.
  useEffect(() => {
    if (saves > 0 && !reducedMotion.matches) water.ring(0, 0, 3)
  }, [water, saves])

  useFrame((_, delta) => {
    updateSpectrum(levels.image.data as Float32Array, mizunagi.live.spectrum, delta)
    levels.needsUpdate = true

    if (reducedMotion.matches) water.settle(target)
    else water.step(target, delta)
    ;(curve.image.data as Float32Array).set(water.height)
    curve.needsUpdate = true

    const { showCurve, reveal, rings } = material.uniforms
    showCurve.value = approach(showCurve.value, Number(editing), 8, delta)
    if (marks.current) {
      marks.current.visible = showCurve.value > 0.01
      for (const mesh of marks.current.children) {
        ;((mesh as Mesh).material as Material).opacity = showCurve.value * LABEL_OPACITY
      }
    }
    reveal.value = approach(reveal.value, Number(shown), shown ? 3.5 : 7, delta)
    ;(rings.value as Vector4[]).forEach((ring, i) => {
      const { x, y, age, reach } = water.rings[i] ?? { x: 0, y: 0, age: -1, reach: 1 }
      ring.set(x, y, age, reach)
    })
  })

  return (
    <group ref={plane}>
      <mesh
        position-y={HEIGHT / 2}
        material={material}
        onDoubleClick={(event) => {
          const free = profile.bands.findIndex((band) => !isUsed(band))
          const point = toPlane(event.ray)
          if (!editing || free < 0 || !point) return
          const { hz, gain } = bandAt(point)
          mizunagi.setBand(free, { ...FLAT_BAND, enabled: true, hz, gain: detentGain(gain) })
          onSelect(free)
        }}
      >
        <planeGeometry args={[WIDTH, HEIGHT]} />
      </mesh>
      <group ref={marks} visible={false}>
        {TICKS.map(([hz, text]) => (
          <Label key={hz} text={text} height={label} x={hzToX(hz)} y={HEIGHT + label} opacity={0} />
        ))}
        {[MAX_GAIN, 0, -MAX_GAIN].map((gain) => (
          <Label
            key={gain}
            text={gain > 0 ? `+${gain}` : String(gain).replace('-', '\u2212')}
            height={label}
            x={-WIDTH / 2 - 3}
            y={gainToY(gain)}
            align={1}
            opacity={0}
          />
        ))}
      </group>
      <Pucks
        mizunagi={mizunagi}
        bands={profile.bands}
        shown={editing}
        water={water}
        toPlane={toPlane}
        selected={selected}
        focused={focused}
        onSelect={onSelect}
      />
    </group>
  )
}
