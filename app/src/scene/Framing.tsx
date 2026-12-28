import { useFrame, useThree } from '@react-three/fiber'
import { useRef } from 'react'
import { MathUtils, type PerspectiveCamera, Vector3 } from 'three'
import { reducedMotion } from './Cable'

export const FOV = 22
const WIDE = 860 // Keep in sync with app.css
const PANEL = 340
const TRAVEL_MS = 1000

export type View = 'closed' | 'overview' | 'eq'

/** Camera direction in degrees, the point it looks at, and the area to fit in mm. */
const POSES = {
  closed: { polar: 48, azimuth: -22, x: 0, z: 6, width: 200, height: 150, panel: 0 },
  overview: { polar: 48, azimuth: -22, x: 4, z: -52, width: 250, height: 196, panel: 0 },
  // Straight down on the graph, with the LED bar still in view.
  eq: { polar: 0.5, azimuth: 0, x: -3, z: -82, width: 232, height: 168, panel: PANEL },
}
type Pose = (typeof POSES)[View]

const ease = (t: number) => (t < 0.5 ? 4 * t ** 3 : 1 - (2 - 2 * t) ** 3 / 2)

const between = (from: Pose, to: Pose, t: number) =>
  Object.fromEntries(
    Object.keys(from).map((key) => [key, MathUtils.lerp(from[key as keyof Pose], to[key as keyof Pose], t)]),
  ) as Pose

/** Moves the camera between views. */
export function Framing({ view }: { view: View }) {
  const camera = useThree((state) => state.camera) as PerspectiveCamera
  const size = useThree((state) => state.size)
  const travel = useRef({ view, from: POSES[view], pose: POSES[view], start: -Infinity })

  useFrame(({ invalidate }) => {
    const now = performance.now()
    const state = travel.current
    if (state.view !== view) travel.current = { view, from: state.pose, pose: state.pose, start: now }
    const { from, start } = travel.current
    const progress = reducedMotion.matches ? 1 : Math.min(1, (now - start) / TRAVEL_MS)
    const pose = between(from, POSES[view], ease(progress))
    travel.current.pose = pose
    if (progress < 1) invalidate()

    const panel = size.width >= WIDE ? pose.panel : 0
    const tangent = 2 * Math.tan(MathUtils.degToRad(FOV / 2))
    const distance = Math.max(pose.height, (pose.width * size.height) / (size.width - panel)) / tangent
    const target = new Vector3(pose.x, 0, pose.z)
    camera.position
      .setFromSphericalCoords(distance, MathUtils.degToRad(pose.polar), MathUtils.degToRad(pose.azimuth))
      .add(target)
    camera.lookAt(target)
    camera.setViewOffset(size.width, size.height, panel / 2, 0, size.width, size.height)
  })
  return null
}
