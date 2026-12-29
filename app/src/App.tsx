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

import { useEffect, useRef, useState, useSyncExternalStore } from 'react'
import type { Mizunagi } from './device/device'
import type { Playback } from './device/protocol'
import type { View } from './scene/Framing'
import { KEYS } from './scene/keys'
import { Outlines } from './scene/Parts'
import { Scene } from './scene/Scene'
import { formatDb, formatRate } from './ui/format'
import { Panel } from './ui/Panel'
import { Status } from './ui/Status'

export function App({ mizunagi }: { mizunagi: Mizunagi }) {
  const snapshot = useSyncExternalStore(mizunagi.subscribe, mizunagi.snapshot)
  const [wanted, setView] = useState<View>('overview')
  const [focused, setFocused] = useState<View | number | null>(null)
  const [selected, setSelected] = useState<number | null>(null)
  const [saves, setSaves] = useState(0)
  const back = useRef<HTMLButtonElement>(null)
  const enter = useRef<Partial<Record<View, HTMLButtonElement | null>>>({})
  const previous = useRef<View>('closed')
  const { phase, playback, notice } = snapshot
  const open = phase === 'open'
  const view = open ? wanted : 'closed'
  const inside = view === 'eq' || view === 'status'

  useEffect(() => {
    if (!inside) return
    const leave = (event: KeyboardEvent) => {
      // Escape closes a menu or dialog first.
      if (event.key === 'Escape' && !document.querySelector(':popover-open, dialog[open]')) setView('overview')
    }
    window.addEventListener('keydown', leave)
    return () => window.removeEventListener('keydown', leave)
  }, [inside])

  // The control that switched the view is gone, so hand focus to its counterpart.
  useEffect(() => {
    setFocused(null)
    const from = previous.current
    previous.current = view
    const lost = document.activeElement === document.body || document.activeElement?.closest('.panel')
    if (from !== 'closed' && lost) (view === 'overview' ? enter.current[from] : back.current)?.focus()
  }, [view])

  return (
    <main className={view}>
      <header>
        <h1>Mizunagi</h1>
        {!open && <a href="https://gitlab.com/wolf-yuan/mizunagi">Source code</a>}
        {inside && (
          <button ref={back} className="icon" aria-label="Back" onClick={() => setView('overview')}>
            <svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true">
              <path d="M10 3 5 8l5 5" />
            </svg>
          </button>
        )}
      </header>
      {view === 'overview' &&
        // Keyboard and screen reader access to the keys on the desk, which light up on focus.
        KEYS.map((key) => (
          <button
            key={key.view}
            ref={(button) => {
              enter.current[key.view] = button
            }}
            className="sr-only"
            onClick={() => setView(key.view)}
            onFocus={(event) => event.currentTarget.matches(':focus-visible') && setFocused(key.view)}
            onBlur={() => setFocused(null)}
          >
            {key.label}
          </button>
        ))}
      <div className="stage" role="img" aria-label="Mizunagi with its LED meter and live spectrum">
        <Scene
          mizunagi={mizunagi}
          snapshot={snapshot}
          view={view}
          focused={focused}
          onView={setView}
          selected={selected}
          onSelect={setSelected}
          saves={saves}
        />
        <Outlines />
      </div>
      {open && playback && <Readout playback={playback} />}
      {open && (
        <Panel
          active={view === 'eq'}
          mizunagi={mizunagi}
          snapshot={snapshot}
          selected={selected}
          onSelect={setSelected}
          onFocus={setFocused}
          onSaved={() => setSaves((count) => count + 1)}
        />
      )}
      {open && <Status active={view === 'status'} mizunagi={mizunagi} snapshot={snapshot} />}
      {!open && (
        <div className="connect">
          {mizunagi.supported ? (
            <button className="primary" onClick={() => void mizunagi.connect()} disabled={phase === 'opening'}>
              {phase === 'opening' ? 'Connecting' : 'Connect'}
            </button>
          ) : (
            <p>This browser can't reach USB devices. Open this page in Chrome or Edge on a computer.</p>
          )}
        </div>
      )}
      <p className="notice" role="status">
        {notice}
      </p>
    </main>
  )
}

function Readout({ playback }: { playback: Playback }) {
  const { highSpeed, streaming, plugged, rate, bitDepth, muted, attenuation } = playback
  const problem = !highSpeed
    ? 'Needs a USB 2.0 high-speed port'
    : !plugged
      ? 'No headphones'
      : !streaming
        ? 'Nothing playing'
        : null
  return (
    <dl className="readout">
      <div>
        <dt>Volume</dt>
        <dd>{muted ? 'Muted' : formatDb(-attenuation / 2)}</dd>
      </div>
      <div>
        <dt>Sample rate</dt>
        <dd>{problem ?? formatRate(rate)}</dd>
      </div>
      {!problem && bitDepth && (
        <div>
          <dt>Bit depth</dt>
          <dd>{bitDepth}-bit</dd>
        </div>
      )}
    </dl>
  )
}
