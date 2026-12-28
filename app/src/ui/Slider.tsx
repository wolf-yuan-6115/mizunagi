import { useEffect, useId, useRef } from 'react'

/** A labelled range input with an editable value. `toSlider` and `fromSlider` bend the track. */
export function Slider({ label, unit, value, min, max, digits, onChange, toSlider = (n) => n, fromSlider = (n) => n }: {
  label: string
  unit?: string
  value: number
  min: number
  max: number
  digits: number
  onChange: (value: number) => void
  toSlider?: (value: number) => number
  fromSlider?: (position: number) => number
}) {
  const id = useId()
  const low = toSlider(min)
  const high = toSlider(max)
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
        {unit}
      </span>
      <input
        id={id}
        type="range"
        min={low}
        max={high}
        step={(high - low) / 480}
        value={toSlider(value)}
        aria-valuetext={`${text} ${unit ?? ''}`.trim()}
        onChange={(event) => onChange(fromSlider(event.currentTarget.valueAsNumber))}
      />
    </div>
  )
}
