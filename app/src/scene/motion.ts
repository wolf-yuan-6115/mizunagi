import { MathUtils } from 'three'

export const reducedMotion = matchMedia('(prefers-reduced-motion: reduce)')

/** Moves toward a target at a rate that does not depend on the frame rate. Jumps with reduced motion. */
export const approach = (value: number, target: number, rate: number, delta: number) =>
  reducedMotion.matches ? target : MathUtils.damp(value, target, rate, Math.min(delta, 0.05))
