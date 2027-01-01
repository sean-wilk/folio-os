// Original two-ink prints for the Classic. Quantise here, never during power-down.
import { writeFileSync } from 'node:fs'
const { sin, cos, abs, sqrt, round, floor } = Math
const width = 240,
  height = 400
const grid = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]
const pixels = new Uint8Array(width * height)
let seed
const random = () => ((seed = (Math.imul(1664525, seed) + 1013904223) >>> 0) >>> 8) / 16777216
function dot(x, y, tone = 16) {
  x = round(x)
  y = round(y)
  if (x >= 0 && x < width && y >= 0 && y < height)
    pixels[y * width + x] = tone > grid[(y & 3) * 4 + (x & 3)] ? 1 : 0
}
function rect(x, y, w, h, v) {
  for (let i = 0; i < w; i++) for (let j = 0; j < h; j++) dot(x + i, y + j, v)
}
function disk(x, y, r, v) {
  for (let i = -r; i <= r; i++) {
    const dy = floor(sqrt(r * r - i * i))
    rect(x + i, y - dy, 1, dy * 2 + 1, v)
  }
}
function stars(n, h, frame) {
  for (let i = 0; i < n; i++) {
    const x = random() * width,
      y = random() * h
    const size = i % 13 === frame ? 2 : i % 7 === 0 ? 1 : 0
    rect(x - size, y, size * 2 + 1, 1, 0)
    rect(x, y - size, 1, size * 2 + 1, 0)
  }
}
function gull(x, y, s = 1) {
  for (let i = -6; i <= 6; i++) rect(x + i * s, y - round(sin(abs(i) * 0.37) * 2.6 * s), s, s)
}
function waves(t) {
  rect(0, 0, width, 249)
  stars(95, 144, t)
  disk(166, 86, 36, 0)
  // A distant headland, an alternating lighthouse and a rotating beam.
  for (let x = 0; x < width; x++) {
    const y = 182 - 12 * cos(x * 0.024) - 13 * cos(x * 0.041) - 6 * sin(0.08 * x) - 2 * sin(0.12 * x)
    rect(x, y, 1, 49, 9)
    rect(x, y, 1, 2, 0)
    if (x < 60) rect(x, 99 - (0.34 - t * 0.17) * (60 - x), 1, 3 + (60 - x) * 0.27, 10)
  }
  for (let x = 0; x < width; x++) {
    const y = 152 + Math.max(0, x - 65) * 0.71 + 2 * sin(0.22 * x) + sin(0.49 * x)
    if (x < 118) {
      rect(x, y, 1, 80)
      rect(x, y, 1, 1, 0)
      for (let j = 2; j < 36; j++)
        if (sin((x + j * 0.68) * 0.31) + cos(x * 0.74 + j * 0.2) > 1.1) dot(x, y + j, 9)
    }
  }
  for (let y = 0; y < 55; y++) {
    const w = 5 + floor(y / 11)
    rect(60 - w, 101 + y, 2 * w, 1, y % 24 > 13 ? 16 : 0)
    rect(60 - w, 101 + y, 5, 1, 13)
    dot(60 + w, 101 + y, 0)
  }
  for (let i = 0; i < 9; i++) rect(60 - i, 88 + i, i * 2 + 1, 1, 0)
  rect(53, 97, 15, 8, 0)
  rect(54, 97, 2, 8)
  rect(64, 97, 2, 8)
  rect(50, 105, 21, 2, 0)
  rect(60, 85, 1, 6, 0)
  rect(65, 141, 3, 5)
  rect(25, 144, 20, 10, 0)
  for (let i = 0; i < 9; i++) rect(22 + i, 144 - i, 26 - 2 * i, 1, 0)
  rect(32, 148, 3, 6)
  // Nested foam lines and stippled moonlight on the water.
  for (let k = 0; k < 11; k++) {
    const a = 3 + 1.18 * k
    for (let x = 0; x < width; x++) {
      const p = x / (7 + k * 1.7) + k * 1.47 + t * (k % 2 ? 1 : -1) * 0.28
      const y = 190 + k * 11 + k * k * 1.06 + a * (sin(p + 0.65 * sin(p)) + 0.32 * sin(1.61 * p - k))
      const light = abs(x - 166 + 10 * sin(y)) < 27 + k * 3
      rect(x, y, 1, 78)
      rect(x, y, 1, 1 + floor(k * 0.37), 0)
      rect(x, y + 2 + k * 0.36, 1, 3 + k, light ? 6 : 11)
      if (sin(p) > 0.1) rect(x, y + 6 + k * 1.7, 1, 1 + floor(k / 6), 0)
      if (cos(p) > 0.5) rect(x, y + 12 + k * 1.9, 1, 1, 0)
      if (sin(p) < -0.86) {
        disk(x, y - 1, 1 + floor(3 * random()), 0)
        if (random() < 0.45) disk(x, y - 4 - random() * k * 2, round(random()), 0)
      }
    }
  }
}
function balloon(x, y, s) {
  for (let j = -14; j <= 21; j++) {
    const r = j < 6 ? sqrt(225 - j * j) : 14 - (j - 6) * 0.7
    for (let i = -round(s * r); i <= s * r; i++) {
      const a = abs(i) / (s * r)
      rect(
        x + i,
        y + j * s,
        1,
        s,
        a > 0.88 || a < 0.16 || (a > 0.4 && a < 0.66) || j < -12 || j > 18 ? 16 : a > 0.65 ? 5 : 0,
      )
    }
  }
  rect(x - 3 * s, y + 25 * s, 7 * s, 4 * s)
  rect(x - 2 * s, y + 22 * s, s, 4 * s)
  rect(x + 2 * s, y + 22 * s, s, 4 * s)
}
function cloud(x, y, r) {
  // Bright edges of billows rise out of a shaded base.
  for (let i = 0; i < 12; i++) {
    const u = (i / 11 - 0.5) * 3.7,
      sz = round(r * (0.23 + 0.3 * random() + 0.53 * cos(u * 0.79)))
    const h = y - r * 0.36 * cos(u * 1.2),
      w = x + r * u
    disk(w, h, sz + 1)
    disk(w, h, sz, 0)
    disk(w + sz * 0.16, h + sz * 0.37, round(sz * 0.75), 4)
    disk(w - sz * 0.12, h - sz * 0.17, round(sz * 0.65), 0)
  }
  for (let j = 0; j < r; j++) rect(x - 2 * r + j, y + j, 4 * r - 2 * j, 1, j < 0.25 * r ? 0 : 4)
}
function clouds(t) {
  for (let y = 0; y < 400; y++) rect(0, y, width, 1, Math.max(4, 13 - floor(y / 20)))
  disk(59, 72, 32, 0)
  for (let i = 0; i < 29; i++) rect(240 * random() - t * 3, 185 * random(), 3 + random() * 29, 1, 0)
  cloud(9 + 3 * t, 133, 33)
  cloud(244 + 2 * t, 85, 23)
  cloud(179 + 2 * t, 229, 37)
  cloud(45 + t * 4, 222, 18)
  cloud(21 + t * 4, 287, 50)
  cloud(209 + t * 4, 322, 60)
  balloon(135 + 2 * t, 104 - t * 2, 2)
  balloon(68 + t, 162 - t, 1)
  gull(198 + t, 148)
  gull(216 + t, 141)
  gull(109 + t, 59)
  for (let i = 0; i < 5; i++)
    for (let x = 0; x < width; x++) {
      const y = 292 + i * 22 + 22 * cos(0.024 * x + i * 2.1) + 6 * sin(0.058 * x + i)
      rect(x, y, 1, 120, [2, 6, 11, 14, 16][i])
      if (i > 1) rect(x, y - random() * 4, 1, 5)
      else rect(x, y, 1, 1)
    }
}
function pine(x, y, h) {
  rect(x - h * 0.015, y - h, h * 0.035, h)
  for (let j = 0; j < 6; j++) {
    const w = h * (0.05 + j * 0.019),
      base = y - h + j * h * 0.132
    for (let i = 0; i < w; i++) {
      const a = base + i * 1.36 + random() * 0.038 * h
      rect(x - i, a, 1, w * 0.83)
      rect(x + i, a, 1, w * 0.83)
    }
  }
}
function vista(t) {
  rect(0, 0, width, 225, 16)
  stars(116, 134, t)
  disk(90, 79, 30, 0)
  for (let y = 103; y < 195; y++) rect(0, y, width, 1, 14 - floor((y - 103) / 8))
  for (let i = 0; i < 27; i++)
    rect(random() * width - 12 + t * 2, 88 + random() * 55, 4 + random() * 43, 1, 0)
  for (let k = 0; k < 3; k++) {
    for (let x = 0; x < width; x++) {
      const y =
        115 +
        k * 37 +
        abs(x - [164, 61, 213][k]) * 0.61 +
        sin(x * 0.1) * 6 +
        sin(x * 0.25) * 2 +
        sin(x * 0.76) +
        random() * 2
      const shadow = x > [164, 61, 213][k]
      rect(x, y, 1, 100, shadow ? 13 : 5 + 3 * k)
      const ice = 12 + sin(x * 0.31) * 7 + sin(x * 0.12) * 10
      for (let j = 0; j < ice; j++) {
        dot(x + (shadow ? -1 : 1) * j * 0.49, y + j, shadow ? 7 : 0)
      }
    }
  }
  for (let x = 0; x < width; x++) {
    const y = 221 - abs(20 * sin(x * 0.023 + 1.5)) - 4 * random()
    rect(x, y, 1, 44, 13)
    if (x % 4 === 0) pine(x, y + 8, 7 + random() * 16)
  }
  for (let y = 235; y < 380; y++) {
    const shift = round(5 * sin(0.65 * y + t) + 2 * sin(y * 0.31 + t * 0.3))
    for (let x = 0; x < width; x++) {
      const lit = abs(x + shift * 2 - 88) < 12 + (y - 235) * 0.23
      const above = pixels[(469 - y) * width + Math.min(239, Math.max(0, x + shift))]
      dot(x, y, lit ? (y % 5 === 2 ? 10 : 0) : above ? 13 : 6)
    }
    rect(random() * width + shift, y, 2 + random() * 26, 1, 0)
  }
  for (let x = 0; x < width; x++) rect(x, 364 - abs(105 - x) * 0.49 + 6 * sin(x * 0.06), 1, 130)
  for (const [x, h] of [
    [6, 151],
    [25, 119],
    [42, 70],
    [52, 40],
    [169, 28],
    [184, 45],
    [201, 94],
    [227, 155],
    [239, 102],
  ])
    pine(x, 354, h)
  for (let x = 84; x < 206; x++) {
    const y = 341 + abs(129 - x) * 0.5 + sin(x * 0.35)
    rect(x, y, 1, 50)
    if (x < 107) rect(x, y, 1, 1, 0)
  }
  rect(107, 321, 46, 25)
  rect(139, 299, 5, 17)
  for (let j = 0; j < 23; j++) rect(128 - j * 1.27, 301 + j, 3 + j * 2.54, 1)
  for (let j = 0; j < 4; j++) rect(115 + 5 * (j % 2), 327 + floor(j / 2) * 5, 4, 4, 0)
  rect(136, 329, 8, 14, 0)
  for (let i = 0; i < 19; i++)
    disk(142 + sin(i * 0.54 + t * 0.52) * 3 + i * 0.7, 295 - i * 2, 1 + floor(i * 0.22), i < 10 ? 0 : 6)
}
const frames = []
for (const paint of [waves, clouds, vista])
  for (let t = 0; t < 3; t++) {
    seed = 4013
    pixels.fill(0)
    paint(t)
    const bytes = Buffer.alloc(pixels.length / 8)
    pixels.forEach((v, i) => {
      bytes[i >> 3] |= v << (7 - (i & 7))
    })
    frames.push('{' + bytes.join(',') + '}')
  }
writeFileSync(
  process.argv[2],
  '#pragma once\nnamespace core {\nconstexpr unsigned char Prints[9][12000] = {\n' +
    frames.join(',\n') +
    '\n};\n}\n',
)
