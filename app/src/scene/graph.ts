import { axisToHz, hzToAxis } from '../device/eq'
import { type Band, type Filter, hasGain, isShelf } from '../device/protocol'

// The graph lies on the desk. Points are in mm from the middle of its near edge.
export const WIDTH = 200
export const HEIGHT = 104
const RANGE_DB = 16 // EQ gain at the near and far edges

export const ACCENT = '#6cb4ff'

export interface Point {
  x: number
  y: number
}

export const hzToX = (hz: number) => WIDTH * (hzToAxis(hz) - 0.5)
export const gainToY = (gain: number) => HEIGHT * (0.5 + gain / (2 * RANGE_DB))

// A shelf has half its gain at the set frequency, so its puck sits on the curve there.
const gainScale = (type: Filter) => (isShelf(type) ? 2 : 1)

export const bandPoint = (band: Band): Point => ({
  x: hzToX(band.hz),
  y: gainToY(band.gain / gainScale(band.type)),
})

export function bandAt({ x, y }: Point, type: Filter = 'peak') {
  const axis = Math.min(1, Math.max(0, x / WIDTH + 0.5))
  const gain = hasGain(type) ? (y / HEIGHT - 0.5) * 2 * RANGE_DB * gainScale(type) : 0
  return { axis, hz: axisToHz(axis), gain }
}

export const onGraph = ({ x, y }: Point) => Math.abs(x) < WIDTH / 2 + 7 && y > -4 && y < HEIGHT + 7
