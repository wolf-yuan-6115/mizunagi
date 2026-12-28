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
