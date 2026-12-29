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

import { type RefObject, useMemo, useRef, useState } from 'react'
import { formatApo, parseApo } from '../device/apo'
import type { Profile } from '../device/protocol'
import { formatGain } from './format'

const LONGEST = 200_000 // Characters. Far more than any filter list.

/** Reads Equalizer APO text into the current profile. */
export function ImportDialog({ ref, profile, dirty, onImport }: {
  ref: RefObject<HTMLDialogElement | null>
  profile: number
  dirty: boolean
  onImport: (profile: Profile) => void
}) {
  const [text, setText] = useState('')
  const result = useMemo(() => parseApo(text), [text])
  const { count, notes } = result
  const { preamp } = result.profile
  const open = async (file?: File) => file && setText((await file.slice(0, LONGEST).text()).replace(/^\ufeff/, ''))

  return (
    <dialog ref={ref} className="exchange" aria-labelledby="import" onClose={() => setText('')}>
      <form method="dialog">
        <h2 id="import">Import to profile {profile}</h2>
        <textarea
          aria-label="Equalizer APO filters"
          placeholder={'Preamp: -3.0 dB\nFilter 1: ON PK Fc 1000 Hz Gain 3.0 dB Q 1.00'}
          spellCheck={false}
          wrap="off"
          autoFocus
          value={text}
          onChange={(event) => setText(event.currentTarget.value.slice(0, LONGEST))}
          onDragOver={(event) => event.dataTransfer.types.includes('Files') && event.preventDefault()}
          onDrop={(event) => {
            const [file] = event.dataTransfer.files
            if (!file) return
            event.preventDefault()
            void open(file)
          }}
        />
        <div className="result" role="status">
          {text.trim() && (
            <p>
              {count === 0
                ? 'No filters found'
                : `${count} ${count === 1 ? 'band' : 'bands'}, ${preamp === null ? 'auto preamp' : `preamp ${formatGain(preamp)}`}`}
            </p>
          )}
          {notes.length > 0 && (
            <ul>
              {notes.map((note) => (
                <li key={note}>{note}</li>
              ))}
            </ul>
          )}
          {dirty && count > 0 && <p>Your unsaved changes will be replaced.</p>}
        </div>
        <div className="actions">
          <label className="file">
            <input
              type="file"
              accept=".txt,text/plain"
              onChange={(event) => {
                void open(event.currentTarget.files?.[0])
                event.currentTarget.value = '' // Lets the same file be opened again.
              }}
            />
            Open file
          </label>
          <button>Cancel</button>
          <button className="primary" disabled={count === 0} onClick={() => onImport(result.profile)}>
            Import
          </button>
        </div>
      </form>
    </dialog>
  )
}

/** Shows the current bands as Equalizer APO text. */
export function ExportDialog({ ref, slot, profile, preamp }: {
  ref: RefObject<HTMLDialogElement | null>
  slot: number
  profile: Profile
  preamp: number
}) {
  const field = useRef<HTMLTextAreaElement>(null)
  const [copied, setCopied] = useState(false)
  const text = formatApo(profile, preamp)

  const copy = async () => {
    try {
      await navigator.clipboard.writeText(text)
      setCopied(true)
    } catch {
      field.current?.select() // Without clipboard access the text is ready to copy by hand.
    }
  }
  const download = () => {
    const url = URL.createObjectURL(new Blob([text], { type: 'text/plain' }))
    const link = document.createElement('a')
    link.href = url
    link.download = `Mizunagi profile ${slot}.txt`
    link.click()
    setTimeout(() => URL.revokeObjectURL(url), 1000)
  }

  return (
    <dialog ref={ref} className="exchange" aria-labelledby="export" onClose={() => setCopied(false)}>
      <form method="dialog">
        <h2 id="export">Export profile {slot}</h2>
        <textarea ref={field} aria-label="Equalizer APO filters" readOnly wrap="off" value={text} />
        <div className="actions">
          <button>Close</button>
          <button type="button" onClick={download}>
            Download
          </button>
          <button type="button" className="primary" onClick={() => void copy()}>
            <span aria-live="polite">{copied ? 'Copied' : 'Copy'}</span>
          </button>
        </div>
      </form>
    </dialog>
  )
}
