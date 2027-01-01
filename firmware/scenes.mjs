import { writeFileSync } from 'node:fs'
import { pixels } from '../src/art.js'

// Precompute six monochrome scenes in flash. Bit 7 is the leftmost pixel.
const tones = [0, 2, 5, 8, 12, 16, 0, 16, 3, 0]
const bayer = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]
const scenes = []
for (let i = 0; i < 6; i++) {
  const data = pixels({ bare: true, theme: ['ridge', 'coast', 'rail'][i % 3], night: i % 2 === 1, seed: 41628 + i })
  const bytes = new Uint8Array(254 * 60)
  for (let y = 0; y < 254; y++)
    for (let x = 0; x < 480; x++) {
      const code = data[(y >> 1) * 240 + (x >> 1)]
      if (bayer[(y % 4) * 4 + (x % 4)] < tones[code]) bytes[y * 60 + (x >> 3)] |= 128 >> (x % 8)
    }
  scenes.push(
    '{' + Array.from({ length: 254 }, (_, y) => bytes.slice(y * 60, y * 60 + 60).join(',')).join(',\n') + '}',
  )
}
writeFileSync(
  process.argv[2],
  '#pragma once\n#include <cstdint>\nstatic constexpr uint8_t SCENES[6][254 * 60] = {\n' +
    scenes.join(',\n') +
    '\n};\n',
)

// Bundle the same verified example apps and loadouts as the desktop prototype.
import { readFileSync } from 'node:fs'
const builtins = () => JSON.parse(readFileSync(new URL('../apps/builtins.json', import.meta.url), 'utf8'))
import { join, dirname } from 'node:path'
writeFileSync(
  join(dirname(process.argv[2]), 'FolioBuiltins.generated.h'),
  '#pragma once\nnamespace folio {\n' +
    Object.entries(builtins())
      .map(
        ([key, obj]) =>
          'inline constexpr char ' + key + '[] = ' + JSON.stringify(JSON.stringify(obj)) + ';\n',
      )
      .join('') +
    '}\n',
)
