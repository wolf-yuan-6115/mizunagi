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

import { MathUtils } from 'three'

export const reducedMotion = matchMedia('(prefers-reduced-motion: reduce)')

/** Moves toward a target at a rate that does not depend on the frame rate. Jumps with reduced motion. */
export const approach = (value: number, target: number, rate: number, delta: number) =>
  reducedMotion.matches ? target : MathUtils.damp(value, target, rate, Math.min(delta, 0.05))
