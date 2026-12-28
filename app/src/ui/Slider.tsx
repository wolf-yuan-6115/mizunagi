import { type CSSProperties, useEffect, useId, useRef } from 'react'

/**
 * A fader with an editable value. `toSlider` and `fromSlider` bend the track, `origin` is where its
 * fill starts, and `catches` adjusts values set by dragging.
 */
export function Slider({ label, unit, value, min, max, digits, onChange, toSlider, fromSlider = (n) => n, origin = min, catches = (n) => n }: {
  label: string
  unit?: string
  value: number
  min: number
  max: number
  digits: number
  onChange: (value: number) => void
  toSlider?: (value: number) => number
  fromSlider?: (position: number) => number
  origin?: number
  catches?: (value: number) => number
}) {
  const id = useId()
  const place = toSlider ?? ((n: number) => n)
  const low = place(min)
  const high = place(max)
  const share = (n: number) => (place(n) - low) / (high - low)
  const dragging = useRef(false)
  const field = useRef<HTMLInputElement>(null)
  const text = value.toFixed(digits)

  // The field keeps a draft while typing and follows the value otherwise.
  useEffect(() => {
    if (field.current) field.current.value = text
  }, [text])
  const commit = () => {
    const input = field.current
    if (!input || input.value === text) return
    const next = Math.min(max, Math.max(min, input.valueAsNumber))
    input.value = Number.isFinite(next) ? next.toFixed(digits) : text
    if (Number.isFinite(next)) onChange(next)
  }
  return (
    <div className="slider">
      <label htmlFor={id}>{label}</label>
      <span className="value">
        <input
          ref={field}
          type="number"
          aria-label={unit ? `${label} in ${unit}` : label}
          defaultValue={text}
          min={min}
          max={max}
          step={10 ** -digits}
          onBlur={commit}
          onKeyDown={(event) => event.key === 'Enter' && commit()}
        />
        {unit && <span>{unit}</span>}
      </span>
      <input
        id={id}
        type="range"
        min={low}
        max={high}
        // A bent track moves in even steps. A straight one moves by the last digit shown.
        step={toSlider ? (high - low) / 480 : 10 ** -digits}
        value={place(value)}
        style={{ '--at': share(value), '--from': share(origin) } as CSSProperties}
        data-notch={origin > min || undefined}
        aria-valuetext={`${text} ${unit ?? ''}`.trim()}
        onPointerDown={() => (dragging.current = true)}
        onPointerUp={() => (dragging.current = false)}
        onPointerCancel={() => (dragging.current = false)}
        onChange={(event) => {
          const next = fromSlider(event.currentTarget.valueAsNumber)
          onChange(dragging.current ? catches(next) : next)
        }}
      />
    </div>
  )
}
