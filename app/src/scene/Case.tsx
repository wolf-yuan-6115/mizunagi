import { useGLTF } from '@react-three/drei'
import { useFrame } from '@react-three/fiber'
import { useMemo } from 'react'
import { Color, type Mesh, type MeshStandardMaterial, Vector3 } from 'three'
import type { Mizunagi } from '../device/device'
import { LedBar, LEDS } from '../device/leds'
import { decibels } from '../device/protocol'
import MODEL from './mizunagi.glb?url'

useGLTF.preload(MODEL, false)

// LED row and lid height from case/builder/build_case.py, in mm.
const LED_X = -24.164
const LED_PITCH = 4.196
const LED_Z = -22.075
const LID = 9.5

const leds = { value: Array.from({ length: LEDS }, () => new Vector3()) }

/** Lights the resin lid from below, where the light guide sits. */
function lightLid(material: MeshStandardMaterial) {
  material.onBeforeCompile = (shader) => {
    shader.uniforms.leds = leds
    shader.vertexShader = shader.vertexShader
      .replace('#include <common>', '#include <common>\nvarying vec3 vCase;')
      .replace('#include <project_vertex>', '#include <project_vertex>\nvCase = (modelMatrix * vec4(transformed, 1.0)).xyz;')
    shader.fragmentShader = shader.fragmentShader
      .replace('#include <common>', `#include <common>\nvarying vec3 vCase;\nuniform vec3 leds[${LEDS}];`)
      .replace(
        '#include <emissivemap_fragment>',
        `#include <emissivemap_fragment>
        if (vCase.y > ${LID.toFixed(1)}) {
          float across = abs(vCase.z - ${LED_Z.toFixed(3)});
          float bar = 1.0 - smoothstep(1.3, 2.7, across);
          for (int i = 0; i < ${LEDS}; i++) {
            float along = abs(vCase.x - ${LED_X.toFixed(3)} - float(i) * ${LED_PITCH.toFixed(3)});
            float spot = 1.0 - smoothstep(1.2, 3.0, along);
            float spill = exp(-length(vec2(along, across)) / 5.0);
            // The lit strip outshines the room light on it.
            float intensity = max(max(leds[i].r, leds[i].g), leds[i].b);
            diffuseColor.rgb *= 1.0 - 0.75 * bar * spot * intensity;
            totalEmissiveRadiance += leds[i] * (bar * spot * 1.1 + spill * 0.12);
          }
        }`,
      )
  }
}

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
      if (mesh.name.startsWith('Case')) lightLid(material)
    })
  }, [scene])

  useFrame(() => {
    const color = new Color()
    bar.update(performance.now(), mizunagi.snapshot().playback, decibels(mizunagi.live.peak)).forEach(([r, g, b], i) => {
      color.setRGB(r, g, b, 'srgb')
      leds.value[i].set(color.r, color.g, color.b)
    })
  })

  return <primitive object={scene} />
}
