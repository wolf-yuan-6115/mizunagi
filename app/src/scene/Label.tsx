import { useEffect, useMemo } from 'react'
import { CanvasTexture, SRGBColorSpace } from 'three'

const SIZE = 64 // Pixels per em

/** Text drawn in the scene, in the same font as the page. `height` is the em size in mm. */
export function Label({ text, height, x, y, align = 0, opacity = 1, color = '#e4e2dc' }: {
  text: string
  height: number
  x: number
  y: number
  /** 0 centers the text on x, -1 starts it there and 1 ends it there. */
  align?: -1 | 0 | 1
  opacity?: number
  color?: string
}) {
  const { texture, aspect } = useMemo(() => {
    const canvas = document.createElement('canvas')
    const context = canvas.getContext('2d')!
    const font = `${SIZE}px "Space Mono"`
    context.font = font
    canvas.width = Math.ceil(context.measureText(text).width)
    canvas.height = SIZE * 1.4
    context.font = font
    context.fillStyle = '#fff'
    context.textBaseline = 'middle'
    context.fillText(text, 0, canvas.height / 2)
    const texture = new CanvasTexture(canvas)
    texture.colorSpace = SRGBColorSpace
    texture.anisotropy = 8
    return { texture, aspect: canvas.width / canvas.height }
  }, [text])
  useEffect(() => () => texture.dispose(), [texture])

  const h = height * 1.4
  const w = h * aspect
  return (
    <mesh position={[x - (align * w) / 2, y, 0.1]}>
      <planeGeometry args={[w, h]} />
      <meshBasicMaterial map={texture} color={color} transparent opacity={opacity} depthWrite={false} />
    </mesh>
  )
}
