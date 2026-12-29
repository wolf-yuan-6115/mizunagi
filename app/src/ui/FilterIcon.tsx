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

import { bandResponse } from '../device/eq'
import type { Filter } from '../device/protocol'

export const FILTER_NAMES: Record<Filter, string> = {
  peak: 'Peak',
  lowShelf: 'Low shelf',
  highShelf: 'High shelf',
  lowPass: 'Low pass',
  highPass: 'High pass',
  notch: 'Notch',
}

/** The filter's own response curve at 24 by 16. */
function draw(type: Filter) {
  const shelf = type === 'lowShelf' || type === 'highShelf'
  const gain = type === 'peak' || shelf ? 12 : 0
  const base = type === 'peak' ? 13 : shelf ? 13 : 4
  const points = Array.from({ length: 23 }, (_, i) => {
    const db = bandResponse({ type, enabled: true, hz: 1000, q: 1, gain }, 1000 * 2 ** ((i - 11) / 3), 384000)
    return `${i + 1} ${Math.min(14, base - db * 0.8).toFixed(1)}`
  })
  return `M${points.join('L')}`
}

export const FILTER_PATHS = Object.fromEntries(
  Object.keys(FILTER_NAMES).map((type) => [type, draw(type as Filter)]),
) as Record<Filter, string>

export function FilterIcon({ type }: { type: Filter }) {
  return (
    <svg className="filter-icon" viewBox="0 0 24 16" width="24" height="16" aria-hidden="true">
      <path d={FILTER_PATHS[type]} />
    </svg>
  )
}
