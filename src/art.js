// Pure indexed pixels. No network, fonts, system randomness, or third-party art.
const W = 240,
  H = 127
export const themes = {
  rotate: 'Surprise me',
  ridge: 'High country',
  coast: 'North coast',
  rail: 'Valley line',
}
export const cadences = { daily: 'Daily', twice: 'Twice daily', fixed: 'Fixed' }
const mod = (i, n) => ((i % n) + n) % n
export function sceneFor({ theme, cadence }, date = new Date()) {
  // Use local calendar days, not elapsed 24-hour periods across DST.
  const day = Math.floor(Date.UTC(date.getFullYear(), date.getMonth(), date.getDate()) / 86400000)
  const hour = date.getHours()
  const slot =
    cadence === 'twice' ? day * 2 + (hour < 6 ? -1 : hour < 18 ? 0 : 1) : cadence === 'daily' ? day : 0
  const night = cadence === 'twice' ? mod(slot, 2) === 1 : cadence === 'daily' && mod(slot, 4) === 1
  return { theme: theme === 'rotate' ? ['ridge', 'coast', 'rail'][mod(slot, 3)] : theme, night, seed: slot }
}

export function pixels({ seed, theme, night, bare = false }) {
  let state = Math.imul(seed + 71, 0x9e3779b1) >>> 0 || 1
  function rand(lo, hi) {
    state ^= state << 13
    state ^= state >>> 17
    state ^= state << 5
    return lo + ((state >>> 0) % (hi - lo + 1))
  }
  // 0 sky, 1–5 distant to near, 6 highlights, 7 sun, 8 cloud, 9 windows.
  const p = new Uint8Array(W * H)
  function rect(x, y, w, h, color) {
    x = Math.floor(x)
    y = Math.floor(y)
    if (x >= W || x + w <= 0) return
    for (let j = Math.max(0, y); j < Math.min(y + h, H); j++)
      p.fill(color, j * W + Math.max(0, x), j * W + Math.min(W, x + w))
  }
  const dot = (x, y, color) => rect(x, y, 1, 1, color)
  function disc(cx, cy, r, k) {
    for (let i = -r; i <= r; i++) {
      const dx = Math.floor(Math.sqrt(r * r - i * i))
      rect(cx - dx, cy + i, dx * 2 + 1, 1, k)
    }
  }
  function pine(x, y, h, k) {
    rect(x, y - h, 1, h, k)
    for (let i = 1; i < h * 0.92; i++) {
      const a = Math.floor(((i % Math.ceil(h * 0.23)) + i) * 0.205)
      rect(x - a, y - h + i, 2 * a + 1, 1, k)
      if (rand(0, 4) === 0) dot(x - a - 1, y - h + i + 1, k)
    }
  }
  // Don't put any landmark behind the clock.
  const sx = rand(142, 161),
    sy = rand(21, 32)
  if (night) {
    for (let i = 0; i < 46; i++) {
      const x = rand(118, 236),
        y = rand(3, 61)
      if (i % 8 === 0) {
        rect(x - 2, y, 5, 1, 7)
        rect(x, y - 2, 1, 5, 7)
      } else dot(x, y, 7)
    }
    disc(sx, sy, 13, 7)
    disc(sx - 5, sy - 5, 11, 0)
  } else {
    disc(sx, sy, rand(12, 16), 7)
    for (let i = 0; i < 5; i++) {
      const x = rand(123, 232),
        y = rand(9, 51)
      if (Math.abs(x - sx) < 26 && Math.abs(y - sy) < 10) continue
      rect(x - 12, y, 27, 1, 8)
      rect(x - 6, y - 2, 14, 2, 8)
      rect(x - 2, y - 4, 7, 2, 8)
      rect(x - 23, y + 2, 19, 1, 8)
    }
    for (let i = 0; i < 3; i++) {
      const x = rand(122, 138),
        y = rand(32, 50)
      rect(x - 2, y - 1, 2, 1, 5)
      dot(x, y, 5)
      rect(x + 1, y - 1, 2, 1, 5)
    }
  }
  if (bare) p.fill(0)
  function hills(y0, y1, scale, k, forest = false) {
    let a = 0,
      b = rand(-scale, scale)
    const span = rand(21, 37)
    for (let x = 0; x < W; x++) {
      if (x % span === 0) {
        a = b
        b = rand(-scale, scale)
      }
      let y = Math.floor(y0 + ((y1 - y0) * x) / W + a + ((b - a) * (x % span)) / span) + rand(-1, 1)
      if (x < 114) y = Math.max(y, 79 + Math.floor((114 - x) / 20))
      rect(x, y, 1, H, k)
      if (forest && x % 3 === 0) pine(x, y + 2, rand(4, 10), k)
    }
  }
  function water(y) {
    rect(0, y, W, H - y, 6)
    for (let i = 0; i < 162; i++) {
      const x = rand(0, 238),
        j = rand(y, H - 1)
      rect(x, j, rand(1, 16), 1, Math.abs(x - sx) < rand(4, 15) ? 9 : rand(1, 3))
    }
  }
  if (theme === 'coast') {
    hills(102, 63, 11, 1)
    hills(116, 77, 9, 2)
    water(90)
    for (let i = 0; i < 2; i++) {
      const x = rand(43, 120),
        y = rand(95, 110)
      if (i === 1 && x < 95) continue
      for (let j = 0; j < 10; j++) rect(x - Math.floor(j / 2), y - 11 + j, 1 + Math.floor(j / 2), 1, 4)
      rect(x - 6, y, 12, 1, 5)
      rect(x - 5, y + 1, 9, 1, 5)
    }
    for (let x = 0; x < W; x++) {
      const y = Math.min(132, 84 + Math.floor((224 - x) * 0.54) + rand(-2, 1))
      rect(x, y, 1, 128, 5)
      rect(x, y, 1, rand(2, 6), 3)
    }
    const x = rand(194, 202)
    for (let j = 0; j < 48; j++) {
      const w = 5 + Math.floor(j / 10)
      rect(x - w, 49 + j, 2 * w + 1, 1, 5)
      if (j < 12 || j > 24) rect(x - w + 1, 49 + j, w + 2, 1, 6)
    }
    rect(x - 9, 47, 19, 3, 5)
    rect(x - 6, 38, 13, 9, 5)
    rect(x - 4, 40, 4, 6, 9)
    rect(x + 1, 40, 3, 6, 9)
    for (let j = 0; j < 7; j++) rect(x - j, 32 + j, j * 2 + 1, 1, 5)
    rect(x, 27, 1, 8, 5)
    rect(x - 1, 55, 2, 4, 5)
    rect(x - 2, 80, 3, 5, 5)
    rect(x + 10, 82, 19, 10, 4)
    rect(x + 12, 84, 4, 4, 9)
    for (let j = 0; j < 6; j++) rect(x + 14 - j, 76 + j, 11 + j * 2, 1, 5)
  } else {
    hills(98, 40, 15, 1)
    hills(107, 60, 17, 2)
    hills(114, 85, 12, 3, true)
    if (theme === 'rail') {
      hills(119, 102, 16, 4, true)
      const y = rand(80, 84)
      for (let x = 0; x < W; x++) {
        const a = (x % 31) - 15
        rect(x, y, 1, Math.abs(a) > 12 ? 57 : 21 - Math.round(Math.sqrt(169 - a * a)), 5)
      }
      rect(0, y + 2, W, 1, 3)
      const head = rand(181, 199)
      for (let x = head - 99; x < head - 22; x += 26) {
        rect(x, y - 13, 25, 11, 5)
        rect(x + 2, y - 15, 21, 2, 5)
        for (let j = 0; j < 5; j++) rect(x + 2 + 4 * j, y - 10, 3, 5, 9)
        for (const j of [4, 19]) disc(x + j, y - 2, 2, 5)
      }
      rect(head - 21, y - 10, 22, 9, 5)
      rect(head - 21, y - 15, 9, 12, 5)
      rect(head - 22, y - 16, 11, 2, 5)
      rect(head - 19, y - 13, 5, 4, 9)
      rect(head - 5, y - 16, 4, 8, 5)
      rect(head - 6, y - 17, 6, 2, 5)
      rect(head - 3, y - 8, 4, 3, 9)
      for (let j = 0; j < 3; j++) {
        disc(head - 17 + j * 7, y - 3, 3, 5)
        dot(head - 17 + j * 7, y - 3, 6)
      }
      for (let j = 0; j < 19; j++) {
        const x = head - 3 - j * 2,
          yy = y - 20 - Math.round(Math.sqrt(j) * 3)
        disc(x, yy + rand(-1, 1), 2 + Math.floor(j / 4), j < 6 ? 4 : 3)
      }
    } else {
      water(94)
      for (let x = 108; x < W; x++) {
        const y = 116 - Math.floor((x - 108) / 4) + rand(-1, 1)
        rect(x, y, 1, 50, 4)
        if (x > 155 && x % 4 === 0) pine(x, y + 2, rand(11, 36), 5)
      }
      const x = rand(164, 180),
        y = 91
      rect(x - 14, y - 17, 40, 22, 5)
      rect(x - 12, y - 16, 23, 18, 3)
      for (let j = 0; j <= 16; j++) {
        rect(x - j, y - 33 + j, 15 + 2 * j, 1, 5)
        if (j > 3) rect(x - j + 3, y - 33 + j, (j - 3) * 2, 1, 3)
        rect(x - j - 1, y - 33 + j, 2, 1, 6)
        rect(x + j, y - 33 + j, 2, 1, 6)
      }
      rect(x + 12, y - 38, 5, 15, 5)
      for (let j = 0; j < 8; j++) rect(x + 12 + j, y - 41 - j * 2, rand(2, 5), 1, 2)
      for (const j of [-9, 4, 17]) {
        rect(x + j, y - 13, 5, 7, 9)
        rect(x + j + 2, y - 13, 1, 7, 5)
      }
      rect(x - 2, y - 13, 5, 14, 5)
      rect(x - 23, y + 1, 53, 4, 5)
      rect(x - 39, y + 5, 47, 2, 5)
      for (let i = 0; i < 3; i++) rect(x - 36 + i * 10, y + 4, 2, 8, 5)
      for (let i = 0; i < 22; i++) rect(x + rand(-15, 10), rand(y + 9, 122), rand(1, 6), 1, 9)
    }
  }
  for (let x = 0; x < W; x++) {
    const hill =
      theme === 'rail' ? Math.min(1, Math.abs(x - 120) / 113) : Math.pow(Math.abs(x - 122) / 130, 2.6)
    const y = Math.round(129 - hill * 25) + rand(-1, 2)
    rect(x, y, 1, 30, 5)
    if (x % 6 === 0 && hill > 0.22) pine(x, y + 4, Math.floor(hill * rand(8, 31)), 5)
  }
  for (const x of [6, 15, 28, 222, 233, 239]) pine(x, 119, rand(25, x < 40 ? 43 : 72), 5)
  return p
}
const palettes = {
  ridge: ['#9396f9', '#666edf', '#4144a5', '#252562', '#101238', '#ffdec4', '#fff8ce', '#ffdcca', '#ffc265'],
  coast: ['#7bd1de', '#4796b4', '#246788', '#113958', '#0a1c3b', '#b5e7ec', '#fff7bb', '#ffe4b6', '#ffbf4d'],
  rail: ['#ffc6bc', '#ef8092', '#ab597c', '#653868', '#291d4d', '#ffd6af', '#fff7b4', '#ffdfa2', '#ffe399'],
  night: ['#666abb', '#494d97', '#363677', '#242552', '#111439', '#7c81ce', '#fff1af', '#aaa0fa', '#ffc873'],
}
const skyColors = {
  ridge: ['#3b3896', '#9d9bff', '#ffd4bb'],
  coast: ['#134576', '#54b2c0', '#ffce94'],
  rail: ['#544398', '#ef8092', '#ffba98'],
  night: ['#14174c', '#343885', '#9a80c7'],
}
const rgb = (s) =>
  s
    .slice(1)
    .match(/../g)
    .map((v) => parseInt(v, 16))
function sky(palette, y) {
  const t = Math.min((y / 92) * 2, 1.99),
    i = Math.floor(t)
  return palette[i].map((v, j) => Math.round(v + (palette[i + 1][j] - v) * (t - i)))
}
// Same composition, either 1-bit stipple or a limited palette for the phone.
export function landscape(scene, ink = false) {
  const buffer = pixels(scene),
    canvas = document.createElement('canvas')
  canvas.width = W * 2
  canvas.height = H * 2
  const ctx = canvas.getContext('2d'),
    image = ctx.createImageData(W * 2, H * 2)
  const key = scene.night ? 'night' : scene.theme
  const palette = palettes[key].map(rgb),
    gradient = skyColors[key].map(rgb)
  const white = [255, 255, 255],
    black = [0, 0, 0]
  const tones = [0, 2, 5, 8, 12, 16, 0, 16, 3, 0],
    matrix = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]
  for (let y = 0; y < H * 2; y++) {
    const bg = sky(gradient, y >> 1)
    for (let x = 0; x < W * 2; x++) {
      const code = buffer[(y >> 1) * W + (x >> 1)]
      const col = ink
        ? matrix[(y % 4) * 4 + (x % 4)] < tones[code]
          ? black
          : white
        : code
          ? palette[code - 1]
          : bg
      const i = (y * W * 2 + x) * 4
      image.data[i] = col[0]
      image.data[i + 1] = col[1]
      image.data[i + 2] = col[2]
      image.data[i + 3] = 255
    }
  }
  ctx.putImageData(image, 0, 0)
  return canvas.toDataURL()
}
