import { useFrame } from '@react-three/fiber'
import { useMemo, useRef } from 'react'
import { CatmullRomCurve3, type Group, MathUtils, type Mesh, type MeshStandardMaterial, Vector3 } from 'three'

export const reducedMotion = matchMedia('(prefers-reduced-motion: reduce)')
const OUT = 26 // Distance in mm from which a plug slides in

const PLUGS = {
  // Port centers on the outer face of each chamfer, from case/builder/build_case.py.
  usb: {
    position: [36.03, 3.2, -16.69],
    turn: Math.PI / 4,
    path: [[17, 0, 0], [24, -0.8, 1], [32, -4.4, 6], [40, -5.6, 22], [28, -5.6, 51], [-9, -5.6, 100], [-72, -5.6, 177], [-170, -5.6, 300]],
    radius: 1.9,
  },
  jack: {
    position: [-36.84, 4.1, 12.43],
    turn: (Math.PI * 5) / 4,
    path: [[17, 0, 0], [28, -1, 0], [46, -6.6, -4], [80, -7, -20], [130, -7, -24], [320, -7, 60]],
    radius: 1.5,
  },
} as const

/** A plug and its cable. It slides in when connected and is hidden otherwise. */
export function Cable({ kind, connected }: { kind: keyof typeof PLUGS; connected: boolean }) {
  const { position, turn, path, radius } = PLUGS[kind]
  const curve = useMemo(() => new CatmullRomCurve3(path.map((point) => new Vector3(...point))), [path])
  const group = useRef<Group>(null)
  const travel = useRef(0)

  useFrame((_, delta) => {
    if (!group.current) return
    const target = Number(connected)
    travel.current = reducedMotion.matches ? target : MathUtils.damp(travel.current, target, 7, Math.min(delta, 0.05))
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
          <mesh position={[6, 0, 0]} rotation-z={Math.PI / 2} scale={[0.52, 1, 1]}>
            <capsuleGeometry args={[5.9, 4, 12, 32]} />
            <meshStandardMaterial color="#17181a" roughness={0.55} />
          </mesh>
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
        <mesh position={[18, 0, 0]} rotation-z={Math.PI / 2}>
          <cylinderGeometry args={[radius + 0.2, radius + 1.1, 9, 24]} />
          <meshStandardMaterial color="#141517" roughness={0.7} />
        </mesh>
        <mesh>
          <tubeGeometry args={[curve, 120, radius, 12]} />
          <meshStandardMaterial color="#1b1c1e" roughness={0.75} />
        </mesh>
      </group>
    </group>
  )
}
