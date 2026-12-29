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

import { type Band, FLAT_BAND } from './protocol'

// None matches the factory setting, so a new band stays in use when it is switched off.
const START_HZ = [800, 200, 3200, 80, 10000, 400, 1600, 125, 6400, 40]

/** A band that is off and still has its factory settings is free. */
export const isUsed = (band: Band) => band.enabled || JSON.stringify(band) !== JSON.stringify(FLAT_BAND)

/** Frequency for a new band that keeps clear of the others. */
export function openHz(bands: Band[]) {
  const taken = bands.filter(isUsed)
  const open = START_HZ.find((hz) => taken.every((band) => Math.abs(Math.log2(band.hz / hz)) > 0.4))
  return open ?? START_HZ[0]
}

const DETENT_DB = 0.35

/** Gain for a drag. It catches at zero, like the notch in the middle of a fader. */
export const detentGain = (gain: number) => (Math.abs(gain) < DETENT_DB ? 0 : Math.round(gain * 10) / 10)
