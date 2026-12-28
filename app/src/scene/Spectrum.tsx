import { useCursor } from '@react-three/drei'
import { useFrame } from '@react-three/fiber'
import { useEffect, useMemo, useRef, useState } from 'react'
import { Color, DataTexture, FloatType, type Group, MathUtils, Plane, type Ray, RedFormat, ShaderMaterial, Vector3 } from 'three'
import type { Mizunagi } from '../device/device'
import { axisToHz, hzToAxis, response } from '../device/eq'
import { type Band, decibels, isShelf, MAX_GAIN, type Profile, SPECTRUM_BANDS } from '../device/protocol'
import { Label } from './Label'

const WIDTH = 200
const HEIGHT = 104
const LABEL = 5.6
const FLOOR_DB = -96
const RANGE_DB = 16 // EQ gain at the top and bottom edges
const CURVE_POINTS = 256
const RELEASE = 9 // Fall rate of the levels, per second

const ACCENT = '#6cb4ff'

const TICKS = [
  [100, '100'],
  [1000, '1k'],
  [10000, '10k'],
] as const

const gainToY = (gain: number) => HEIGHT * (0.5 + gain / (2 * RANGE_DB))
// A shelf has half its gain at the set frequency, so its handle sits on the curve there.
const handleScale = (band: Band) => (isShelf(band.type) ? 2 : 1)
const hzToX = (hz: number) => WIDTH * (hzToAxis(hz) - 0.5)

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
    vec4 color = vec4(light, grid * 0.07);
    float gains = max(max(stroke(vUv.y - ${yOf(MAX_GAIN)}, 1.0), stroke(vUv.y - ${yOf(-MAX_GAIN)}, 1.0)), stroke(vUv.y - 0.5, 1.0));
    color = over(vec4(light, gains * showCurve * 0.12), color);

    float below = smoothstep(0.0, fwidth(vUv.y - level) + 1e-6, level - vUv.y);
    color = over(vec4(light, below * mix(0.04, 0.34, vUv.y)), color);
    color = over(vec4(light, stroke(vUv.y - level, 1.5) * 0.95), color);

    color = over(vec4(accent, stroke(vUv.y - gain, 2.5) * showCurve), color);
    // Dither the fill, which is dark enough to show bands.
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    color.a = clamp(color.a + (noise - 0.5) * 0.012 * step(0.001, color.a), 0.0, 1.0);
    gl_FragColor = color;
    #include <colorspace_fragment>
  }
`

export function Spectrum({ mizunagi, editing, profile, rate, selected, onSelect }: {
  mizunagi: Mizunagi
  /** Shows the EQ curve and its handles. */
  editing: boolean
  profile: Profile
  rate: number
  selected: number | null
  onSelect: (band: number) => void
}) {
  const plane = useRef<Group>(null)
  const { levels, curve, material } = useMemo(() => {
    const levels = row(SPECTRUM_BANDS)
    const curve = row(CURVE_POINTS)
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
      },
    })
    return { levels, curve, material }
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
    const points = curve.image.data as Float32Array
    for (let i = 0; i < CURVE_POINTS; i++) {
      const gain = response(profile.bands, axisToHz(i / (CURVE_POINTS - 1)), rate)
      points[i] = gainToY(gain) / HEIGHT
    }
    curve.needsUpdate = true
  }, [curve, profile, rate])

  useFrame((_, delta) => {
    const shown = levels.image.data as Float32Array
    const latest = mizunagi.live.spectrum
    const fall = Math.exp(-RELEASE * delta)
    for (let i = 0; i < SPECTRUM_BANDS; i++) {
      const target = latest ? Math.max(0, 1 - decibels(latest[i]) / FLOOR_DB) : 0
      // Rise in about two frames and fall slowly, so peaks stay readable.
      shown[i] = target > shown[i] ? target + (shown[i] - target) * 0.35 : target + (shown[i] - target) * fall
    }
    levels.needsUpdate = true

    const { showCurve } = material.uniforms
    showCurve.value = MathUtils.damp(showCurve.value, Number(editing), 8, delta)
  })

  const drag = (index: number, band: Band, ray: Ray) => {
    if (!plane.current) return
    const point = ray
      .clone()
      .applyMatrix4(plane.current.matrixWorld.clone().invert())
      .intersectPlane(new Plane(new Vector3(0, 0, 1)), new Vector3())
    if (!point) return
    const gain = (point.y / HEIGHT - 0.5) * 2 * RANGE_DB * handleScale(band)
    mizunagi.setBand(index, { hz: axisToHz(point.x / WIDTH + 0.5), gain: Math.round(gain * 10) / 10 })
  }

  return (
    <group ref={plane}>
      <mesh position-y={HEIGHT / 2} material={material}>
        <planeGeometry args={[WIDTH, HEIGHT]} />
      </mesh>
      {TICKS.map(([hz, text]) => (
        <Label key={hz} text={text} height={LABEL} x={hzToX(hz)} y={HEIGHT + LABEL} opacity={0.5} />
      ))}
      {editing &&
        [MAX_GAIN, 0, -MAX_GAIN].map((gain) => (
          <Label
            key={gain}
            text={gain > 0 ? `+${gain}` : String(gain).replace('-', '\u2212')}
            height={LABEL}
            x={-WIDTH / 2 - 3}
            y={gainToY(gain)}
            align={1}
            opacity={0.5}
          />
        ))}
      {profile.bands.map(
        (band, index) =>
          editing &&
          band.enabled && (
            <Handle
              key={index}
              x={hzToX(band.hz)}
              y={gainToY(band.gain / handleScale(band))}
              selected={selected === index}
              onGrab={() => onSelect(index)}
              onDrag={(ray) => drag(index, band, ray)}
            />
          ),
      )}
    </group>
  )
}

function Handle({ x, y, selected, onGrab, onDrag }: {
  x: number
  y: number
  selected: boolean
  onGrab: () => void
  onDrag: (ray: Ray) => void
}) {
  const [hovered, setHovered] = useState(false)
  useCursor(hovered, 'grab')
  return (
    <group position={[x, y, 0.2]}>
      <mesh
        onPointerDown={(event) => {
          event.stopPropagation()
          ;(event.target as Element).setPointerCapture(event.pointerId)
          onGrab()
        }}
        onPointerMove={(event) => {
          if (!(event.target as Element).hasPointerCapture(event.pointerId)) return
          event.stopPropagation()
          onDrag(event.ray)
        }}
        onPointerOver={() => setHovered(true)}
        onPointerOut={() => setHovered(false)}
      >
        <circleGeometry args={[7, 24]} />
        <meshBasicMaterial transparent opacity={0} depthWrite={false} />
      </mesh>
      <mesh>
        <circleGeometry args={[selected ? 3.2 : 2.5, 32]} />
        <meshBasicMaterial color={ACCENT} />
      </mesh>
      {!selected && (
        <mesh position-z={0.05}>
          <circleGeometry args={[1.5, 32]} />
          <meshBasicMaterial color="#252628" />
        </mesh>
      )}
    </group>
  )
}
