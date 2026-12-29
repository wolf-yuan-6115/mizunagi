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

import { type RefObject, useEffect, useRef, useState } from 'react'
import { detentGain, isUsed, openHz } from '../device/bands'
import type { Mizunagi, Snapshot, Source } from '../device/device'
import { axisToHz, hzToAxis } from '../device/eq'
import {
  type Band,
  FILTERS,
  FLAT_BAND,
  hasGain,
  isShelf,
  MAX_GAIN,
  MAX_HZ,
  MAX_PREAMP,
  maxQ,
  MIN_HZ,
  MIN_PREAMP,
  PROFILES,
} from '../device/protocol'
import { ExportDialog, ImportDialog } from './Exchange'
import { FILTER_NAMES, FilterIcon } from './FilterIcon'
import { formatGain, formatHz } from './format'
import { Slider } from './Slider'

const SLOTS = Array.from({ length: PROFILES }, (_, i) => i + 1)

export function Panel({ active, mizunagi, snapshot, selected, onSelect, onFocus, onSaved }: {
  /** The panel stays mounted while it fades out. */
  active: boolean
  mizunagi: Mizunagi
  snapshot: Snapshot
  selected: number | null
  onSelect: (band: number | null) => void
  /** Band whose controls have keyboard focus, so that its puck shows it. */
  onFocus: (band: number | null) => void
  onSaved: () => void
}) {
  const { eq, profile, saving } = snapshot
  const list = useRef<HTMLUListElement>(null)

  // Follows a selection made on the desk. On narrow screens the page would scroll the desk away.
  useEffect(() => {
    if (selected === null || !matchMedia('(width >= 860px)').matches) return
    list.current?.querySelector('li:has([aria-expanded=true])')?.scrollIntoView({ block: 'nearest' })
  }, [selected])

  if (!eq || !profile) return null
  const free = profile.bands.findIndex((band) => !isUsed(band))

  const add = () => {
    mizunagi.setBand(free, { ...FLAT_BAND, enabled: true, hz: openHz(profile.bands) })
    onSelect(free)
  }
  const save = async () => {
    const saved = await mizunagi.save()
    if (saved) onSaved()
    return saved
  }

  return (
    <section className="panel" inert={!active} aria-label="Equalizer">
      <Profiles mizunagi={mizunagi} snapshot={snapshot} onSave={save} onSwitch={() => onSelect(null)} />

      <div className="scroll">
        <ul ref={list} className="bands">
          {profile.bands.map(
            (band, index) =>
              isUsed(band) && (
                <li
                  key={index}
                  onFocus={(event) => event.target.matches(':focus-visible') && onFocus(index)}
                  onBlur={() => onFocus(null)}
                >
                  <div className="row">
                    <label className="puck" title={band.enabled ? 'Turn off' : 'Turn on'}>
                      <input
                        type="checkbox"
                        role="switch"
                        aria-label={`${FILTER_NAMES[band.type]} at ${formatHz(band.hz)}`}
                        checked={band.enabled}
                        onChange={(event) => mizunagi.setBand(index, { enabled: event.currentTarget.checked })}
                      />
                      <span className="disc">
                        <FilterIcon type={band.type} />
                        <FilterIcon type={band.type} />
                      </span>
                    </label>
                    <button
                      className="band"
                      aria-expanded={selected === index}
                      onClick={() => onSelect(selected === index ? null : index)}
                    >
                      <span className="sr-only">{FILTER_NAMES[band.type]}</span>
                      <span>{formatHz(band.hz)}</span>
                      <span>{hasGain(band.type) && formatGain(band.gain)}</span>
                    </button>
                  </div>
                  {selected === index && (
                    <Editor
                      band={band}
                      index={index}
                      onChange={(patch) => mizunagi.setBand(index, patch)}
                      onRemove={() => {
                        mizunagi.setBand(index, FLAT_BAND)
                        onSelect(null)
                      }}
                    />
                  )}
                </li>
              ),
          )}
        </ul>
        {free >= 0 && (
          <button className="add" onClick={add}>
            Add band
          </button>
        )}

        <div className="preamp">
          <div className="row">
            <span>Auto preamp</span>
            <span className="value">{profile.preamp === null && formatGain(eq.preamp)}</span>
            <input
              type="checkbox"
              className="switch"
              role="switch"
              aria-label="Auto preamp"
              checked={profile.preamp === null}
              onChange={(event) => mizunagi.setPreamp(event.currentTarget.checked ? null : eq.preamp)}
            />
          </div>
          {profile.preamp !== null && (
            <Slider
              label="Preamp"
              unit="dB"
              value={profile.preamp}
              min={MIN_PREAMP}
              max={MAX_PREAMP}
              digits={1}
              origin={0}
              catches={detentGain}
              onChange={(preamp) => mizunagi.setPreamp(preamp)}
            />
          )}
        </div>

      </div>

      <div className="changes" inert={!eq.dirty}>
        <button onClick={() => void mizunagi.selectProfile(eq.active)} disabled={saving}>
          Revert
        </button>
        <button className="primary" onClick={() => void save()} disabled={saving}>
          {saving ? 'Saving' : 'Save'}
        </button>
      </div>
    </section>
  )
}

function Profiles({ mizunagi, snapshot, onSave, onSwitch }: {
  mizunagi: Mizunagi
  snapshot: Snapshot
  onSave: () => Promise<boolean>
  onSwitch: () => void
}) {
  const { eq, profile, saving, spectrumSource, build } = snapshot
  const dialog = useRef<HTMLDialogElement>(null)
  const menu = useRef<HTMLDivElement>(null)
  const importing = useRef<HTMLDialogElement>(null)
  const exporting = useRef<HTMLDialogElement>(null)
  const [target, setTarget] = useState(1)
  if (!eq || !profile) return null

  // Closing the menu first returns focus to its button, where it goes again after the dialog.
  const show = (next: RefObject<HTMLDialogElement | null>) => {
    menu.current?.hidePopover()
    next.current?.showModal()
  }
  const load = (slot: number) => {
    onSwitch()
    void mizunagi.selectProfile(slot)
  }
  const choose = (slot: number) => {
    if (slot === eq.active) return
    if (!eq.dirty) return load(slot)
    setTarget(slot)
    dialog.current?.showModal()
  }
  const setSource = (source: Source) => void mizunagi.setSpectrumSource(source)

  return (
    <header className="profiles">
      <fieldset className="keys" disabled={saving}>
        <legend className="sr-only">Profile</legend>
        {SLOTS.map((slot) => (
          <label key={slot}>
            <input
              type="radio"
              name="profile"
              aria-label={`Profile ${slot}`}
              checked={slot === eq.active}
              onChange={() => choose(slot)}
            />
            {slot}
          </label>
        ))}
      </fieldset>

      <button className="icon" popoverTarget="menu" aria-label="More">
        <svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true">
          <circle cx="8" cy="3" r="1.4" />
          <circle cx="8" cy="8" r="1.4" />
          <circle cx="8" cy="13" r="1.4" />
        </svg>
      </button>
      <div ref={menu} id="menu" popover="auto">
        <fieldset>
          <legend>Spectrum</legend>
          {(['before', 'after'] as const).map((source) => (
            <label key={source}>
              <input type="radio" name="source" checked={spectrumSource === source} onChange={() => setSource(source)} />
              {source === 'before' ? 'Before EQ' : 'After EQ'}
            </label>
          ))}
        </fieldset>
        <fieldset disabled={saving}>
          <legend>Profile at power-on</legend>
          <div className="keys">
            {SLOTS.map((slot) => (
              <label key={slot}>
                <input
                  type="radio"
                  name="startup"
                  aria-label={`Start with profile ${slot}`}
                  checked={slot === eq.startup}
                  onChange={() => void mizunagi.setStartup(slot)}
                />
                {slot}
              </label>
            ))}
          </div>
        </fieldset>
        <fieldset disabled={saving}>
          <legend>Equalizer APO</legend>
          <div className="pair">
            <button onClick={() => show(importing)}>Import</button>
            <button onClick={() => show(exporting)}>Export</button>
          </div>
        </fieldset>
        <dl>
          <dt>Firmware</dt>
          <dd>{build}</dd>
        </dl>
      </div>

      <ImportDialog
        ref={importing}
        profile={eq.active}
        dirty={eq.dirty}
        onImport={(next) => {
          onSwitch()
          mizunagi.applyProfile(next)
        }}
      />
      <ExportDialog ref={exporting} slot={eq.active} profile={profile} preamp={eq.preamp} />

      <dialog ref={dialog} aria-labelledby="unsaved">
        <form method="dialog">
          <h2 id="unsaved">Save profile {eq.active} first?</h2>
          <p>Switching to profile {target} drops your unsaved changes.</p>
          <div className="actions">
            <button>Cancel</button>
            <button onClick={() => load(target)}>Drop changes</button>
            <button className="primary" onClick={() => void onSave().then((saved) => saved && load(target))}>
              Save
            </button>
          </div>
        </form>
      </dialog>
    </header>
  )
}

function Editor({ band, index, onChange, onRemove }: {
  band: Band
  index: number
  onChange: (patch: Partial<Band>) => void
  onRemove: () => void
}) {
  return (
    <div className="editor">
      <fieldset className="types">
        <legend className="sr-only">Filter</legend>
        {FILTERS.map((type) => (
          <label key={type} title={FILTER_NAMES[type]}>
            <input
              type="radio"
              name={`type-${index}`}
              aria-label={FILTER_NAMES[type]}
              checked={band.type === type}
              onChange={() => onChange({ type })}
            />
            <FilterIcon type={type} />
          </label>
        ))}
      </fieldset>
      <Slider
        label="Frequency"
        unit="Hz"
        value={band.hz}
        min={MIN_HZ}
        max={MAX_HZ}
        digits={0}
        toSlider={hzToAxis}
        fromSlider={axisToHz}
        onChange={(hz) => onChange({ hz })}
      />
      {hasGain(band.type) && (
        <Slider
          label="Gain"
          unit="dB"
          value={band.gain}
          min={-MAX_GAIN}
          max={MAX_GAIN}
          digits={1}
          origin={0}
          catches={detentGain}
          onChange={(gain) => onChange({ gain: Math.round(gain * 10) / 10 })}
        />
      )}
      <Slider
        label={isShelf(band.type) ? 'Slope' : 'Q'}
        value={band.q}
        min={0.1}
        max={maxQ(band.type)}
        digits={2}
        toSlider={Math.log}
        fromSlider={Math.exp}
        onChange={(q) => onChange({ q })}
      />
      <button className="remove" onClick={onRemove}>
        Remove
      </button>
    </div>
  )
}
