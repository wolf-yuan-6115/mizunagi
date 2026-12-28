const signed = (n: number, digits: number) => {
  const text = Math.abs(n).toFixed(digits)
  if (Number(text) === 0) return text
  return (n < 0 ? '\u2212' : '+') + text
}

export const formatGain = (db: number) => `${signed(db, 1)} dB`

/** Level at or below full scale. */
export const formatDb = (db: number) => (db === 0 ? '0 dB' : `\u2212${Math.abs(db).toFixed(1)} dB`)

export const formatRate = (hz: number) => `${hz / 1000} kHz`

export const formatHz = (hz: number) =>
  hz < 1000 ? `${Math.round(hz)} Hz` : `${(hz / 1000).toFixed(hz < 10000 ? 2 : 1).replace(/\.?0+$/, '')} kHz`
