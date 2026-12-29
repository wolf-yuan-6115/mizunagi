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

import '@fontsource/space-mono/latin-400.css'
import '@fontsource/space-mono/latin-700.css'
import './app.css'
import { StrictMode } from 'react'
import { createRoot } from 'react-dom/client'
import { App } from './App'
import { Mizunagi } from './device/device'

const fake = import.meta.env.DEV && new URLSearchParams(location.search).has('fake')
const hid = fake ? (await import('./device/fake')).fakeHid() : navigator.hid
const mizunagi = new Mizunagi(hid)
void mizunagi.reconnect()
document.addEventListener('visibilitychange', () => mizunagi.setHidden(document.hidden))

// The scene draws its labels to a canvas, which does not wait for web fonts.
await document.fonts.load('16px "Space Mono"')

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <App mizunagi={mizunagi} />
  </StrictMode>,
)
