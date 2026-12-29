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

import { type ReactNode, useEffect, useState } from 'react'
import type { Diagnostics, Mizunagi, Snapshot } from '../device/device'
import type { Counters } from '../device/protocol'
import { calloutId, type Part, PARTS } from '../scene/Parts'
import { formatCount, formatDuration } from './format'

export function Status({ active, mizunagi, snapshot }: {
  /** The panel stays mounted while it fades out. */
  active: boolean
  mizunagi: Mizunagi
  snapshot: Snapshot
}) {
  const { diagnostics, build } = snapshot

  useEffect(() => {
    if (!active) return
    mizunagi.watch(true)
    return () => mizunagi.watch(false)
  }, [active, mizunagi])

  return (
    <section className="panel status-panel" inert={!active} aria-label="Status">
      {/* The device clears the values on each visit, which mounts them again. */}
      {diagnostics && <Values diagnostics={diagnostics} build={build} />}
    </section>
  )
}

function Values({ diagnostics, build }: { diagnostics: Diagnostics; build: string }) {
  const { uptime, counters, timing, temperature, dac, measuredRate } = diagnostics
  const [before] = useState(counters)
  const count = (label: string, name: keyof Counters) => (
    <Row label={label}>
      {counters[name] > before[name] && <em>+{formatCount(counters[name] - before[name])} </em>}
      {formatCount(counters[name])}
    </Row>
  )

  return (
    <>
      <Group part="leds">{count('Errors', 'ledErrors')}</Group>
      <Group part="dac">
        <Row label="Model">{dac}</Row>
        <Row label="Measured rate">{measuredRate && `${(measuredRate / 1000).toFixed(3)} kHz`}</Row>
        <Row label="Buffer">
          <meter aria-label="Buffer" max={timing.capacity} value={timing.queued} />
          {Math.round((timing.queued / timing.capacity) * 100)}%
        </Row>
        {count('Underruns', 'underruns')}
        {count('Overruns', 'overruns')}
        {count('Faults', 'faults')}
      </Group>
      <Group part="usb">
        {count('Bad packets', 'badPackets')}
        {count('Transfer errors', 'transferErrors')}
        {count('Power dips', 'powerDips')}
        {count('Power losses', 'powerLosses')}
        {count('Resets', 'resets')}
      </Group>
      <Group part="mcu">
        <Row label="Temperature">{temperature !== null && `${temperature.toFixed(1).replace('-', '\u2212')} °C`}</Row>
        <Row label="Uptime">{formatDuration(uptime)}</Row>
        <Row label="Longest refill">{formatCount(timing.refill)} cycles</Row>
        <Row label="Longest rearm">{formatCount(timing.rearm)} cycles</Row>
        <Row label="Free stack">{formatCount(timing.stack)} bytes</Row>
        <Row label="Firmware">{build}</Row>
      </Group>
    </>
  )
}

/** The values of one part. A line in the scene joins the title to the part on the board. */
function Group({ part, children }: { part: Part; children: ReactNode }) {
  return (
    <section className={part}>
      <h2 id={calloutId(part)}>{PARTS[part].label}</h2>
      <dl>{children}</dl>
    </section>
  )
}

function Row({ label, children }: { label: string; children: ReactNode }) {
  return (
    <div>
      <dt>{label}</dt>
      <dd>{children || '\u2013'}</dd>
    </div>
  )
}
