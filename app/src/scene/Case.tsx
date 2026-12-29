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

import { useGLTF } from '@react-three/drei'
import { useFrame } from '@react-three/fiber'
import { useMemo } from 'react'
import { type Mesh, type MeshStandardMaterial, ShaderMaterial, Vector3 } from 'three'
import type { Mizunagi } from '../device/device'
import { LedBar, reportedBar } from '../device/leds'
import { decibels, LEDS } from '../device/protocol'
import MODEL from './mizunagi.glb?url'

useGLTF.preload(MODEL, false)

// LED row and lid from case/builder/build_case.py, in mm.
const LED_X = -24.164
const LED_PITCH = 4.196
const LED_MIDDLE = LED_X + ((LEDS - 1) / 2) * LED_PITCH
const LED_Z = -22.075
const LID = 9.95 // Top of the lid between the ripples, which rise 1 mm
const DESK = -4.4

const leds = { value: Array.from({ length: LEDS }, () => new Vector3()) }

// Measured from a photo of the device: the light falls to 1/e about every 6.5 mm through the resin.
const light = /* glsl */ `
  uniform vec3 leds[${LEDS}];

  /** Light that spreads through the resin to a point away mm from the LED row. w is how bright the nearest lit LEDs are. */
  vec4 spread(float x, float away) {
    vec3 sum = vec3(0.0);
    vec2 power = vec2(0.0);
    for (int i = 0; i < ${LEDS}; i++) {
      float along = x - ${LED_X.toFixed(3)} - float(i) * ${LED_PITCH.toFixed(3)};
      float share = exp(-length(vec3(along, away, 4.0)) / 6.5);
      float on = max(leds[i].r, max(leds[i].g, leds[i].b));
      sum += leds[i] * share;
      power += vec2(on, 1.0) * on * share;
    }
    return vec4(sum, power.x / max(power.y, 1e-9));
  }

  /** The light guide blends its LEDs into one strip and carries them outward, up to the first ripple at both ends. */
  vec3 strip(float x) {
    vec3 sum = vec3(0.0);
    x = ${LED_MIDDLE.toFixed(3)} + (x - ${LED_MIDDLE.toFixed(3)}) / 1.1;
    for (int i = 0; i < ${LEDS}; i++) {
      float along = (x - ${LED_X.toFixed(3)} - float(i) * ${LED_PITCH.toFixed(3)}) / 4.2;
      sum += leds[i] * exp(-along * along) * 0.56;
    }
    return sum;
  }
`

/** Lights the resin from inside: the strip above the light guide, and the ripples around it. */
function lightResin(material: MeshStandardMaterial) {
  material.onBeforeCompile = (shader) => {
    shader.uniforms.leds = leds
    shader.vertexShader = shader.vertexShader
      .replace('#include <common>', '#include <common>\nvarying vec3 vCase;')
      .replace('#include <project_vertex>', '#include <project_vertex>\nvCase = (modelMatrix * vec4(transformed, 1.0)).xyz;')
    shader.fragmentShader = shader.fragmentShader
      .replace('#include <common>', `#include <common>\nvarying vec3 vCase;\n${light}`)
      .replace(
        '#include <emissivemap_fragment>',
        `#include <emissivemap_fragment>
        float across = abs(vCase.z - ${LED_Z.toFixed(3)});
        float below = max(0.0, ${LID.toFixed(2)} - vCase.y);
        // The flat skin around the strip is bright. Beyond it, crests catch more of the light than valleys.
        float crest = smoothstep(0.0, 0.9, vCase.y - ${LID.toFixed(2)});
        vec4 light = spread(vCase.x, length(vec2(across, below)));
        float power = max(light.w, 0.001);
        vec3 glow = light.rgb * mix(mix(0.95, 0.42, smoothstep(3.0, 6.5, across)), 1.0, crest);
        // One channel must not clip before the others, or the color shifts.
        glow /= max(1.0, length(glow) / power);
        // The strip covers the glow as far as its LEDs are on, which keeps its brightness even where colors meet.
        vec3 bar = strip(vCase.x);
        float level = length(bar);
        float shape = level / power * (1.0 - smoothstep(0.6, 4.2, across)) * step(below, 0.5);
        vec3 lit = mix(glow, bar / max(level, 0.001) * power, smoothstep(0.1, 0.65, shape));
        // Bright light from inside outshines the room light on the surface.
        diffuseColor.rgb *= 1.0 - 0.9 * min(1.0, length(lit) / power) * smoothstep(0.0, 0.5, power);
        totalEmissiveRadiance += lit;`,
      )
  }
}

/** The light that leaves the rear wall and falls on the desk. */
const spill = new ShaderMaterial({
  uniforms: { leds },
  transparent: true,
  depthWrite: false,
  vertexShader: /* glsl */ `
    varying vec3 vCase;
    void main() {
      vCase = (modelMatrix * vec4(position, 1.0)).xyz;
      gl_Position = projectionMatrix * viewMatrix * vec4(vCase, 1.0);
    }
  `,
  fragmentShader: /* glsl */ `
    varying vec3 vCase;
    ${light}
    void main() {
      // The page shows through the canvas, so the light covers it instead of adding to it.
      vec3 color = spread(vCase.x, abs(vCase.z - ${LED_Z.toFixed(3)})).rgb;
      float level = length(color);
      gl_FragColor = vec4(color / max(level, 0.001), min(0.5, level * 0.3));
      #include <colorspace_fragment>
    }
  `,
})

export function Case({ mizunagi }: { mizunagi: Mizunagi }) {
  const { scene } = useGLTF(MODEL, false)
  const bar = useMemo(() => new LedBar(), [])

  useMemo(() => {
    scene.traverse((object) => {
      if (!('isMesh' in object)) return
      const mesh = object as Mesh
      mesh.castShadow = mesh.receiveShadow = true
      const material = mesh.material as MeshStandardMaterial
      material.metalness = 0
      material.roughness = 0.62
      if (mesh.name.startsWith('Case')) lightResin(material)
    })
  }, [scene])

  useFrame(() => {
    // The LEDs dim with PWM, so their channels are linear light and need no color conversion.
    const { leds: frame, peak } = mizunagi.live
    const colors = frame ? reportedBar(frame) : bar.update(performance.now(), mizunagi.snapshot().playback, decibels(peak))
    colors.forEach((color, i) => leds.value[i].set(...color))
  })

  return (
    <>
      <primitive object={scene} />
      <mesh material={spill} rotation-x={-Math.PI / 2} position={[LED_MIDDLE, DESK + 0.05, LED_Z]}>
        <planeGeometry args={[110, 80]} />
      </mesh>
    </>
  )
}
