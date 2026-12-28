import { RoundedBox, useCursor } from '@react-three/drei'
import { useFrame } from '@react-three/fiber'
import { useRef, useState } from 'react'
import { type Group, MathUtils } from 'three'
import { reducedMotion } from './Cable'
import { Label } from './Label'

const SIZE = 18
const HEIGHT = 8

/** A key that sits on the desk and switches views. `focused` mirrors its button in the page. */
export function Key({ label, position, focused, pressed, onPress }: {
  label: string
  position: [number, number, number]
  focused: boolean
  pressed: boolean
  onPress: () => void
}) {
  const [hovered, setHovered] = useState(false)
  const [held, setHeld] = useState(false)
  const cap = useRef<Group>(null)
  useCursor(hovered)

  useFrame((_, delta) => {
    if (!cap.current) return
    const target = held || pressed ? -2.6 : 0
    cap.current.position.y = reducedMotion.matches
      ? target
      : MathUtils.damp(cap.current.position.y, target, 24, Math.min(delta, 0.05))
  })

  const lit = hovered || focused || pressed
  return (
    <group position={position}>
      <RoundedBox args={[SIZE + 5, 3, SIZE + 5]} radius={1.4} position-y={1.5} castShadow receiveShadow>
        <meshStandardMaterial color="#1b1c1e" roughness={0.6} />
      </RoundedBox>
      <group ref={cap}>
        <RoundedBox
          args={[SIZE, HEIGHT, SIZE]}
          radius={2}
          smoothness={6}
          position-y={2 + HEIGHT / 2}
          castShadow
          onClick={onPress}
          onPointerDown={() => setHeld(true)}
          onPointerUp={() => setHeld(false)}
          onPointerOver={() => setHovered(true)}
          onPointerOut={() => {
            setHovered(false)
            setHeld(false)
          }}
        >
          <meshStandardMaterial color="#d8d6d1" roughness={0.62} emissive="#6cb4ff" emissiveIntensity={lit ? 0.22 : 0} />
        </RoundedBox>
        <group position-y={2 + HEIGHT} rotation-x={-Math.PI / 2}>
          <Label text={label} height={7} x={0} y={0} color="#252628" />
        </group>
      </group>
    </group>
  )
}
