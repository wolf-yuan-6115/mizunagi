/*
 * Mizunagi firmware and web app for the USB-C headphone DAC
 * Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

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
