// Exercise the compiled product with a disposable, deliberately unprovisionable
// identity. Keep the signing key and optional backup simulation in this process.
import { generateKeyPairSync } from 'node:crypto'
import { readFileSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { execFileSync } from 'node:child_process'
import { audit, pack, rehearse, sha } from './kit.mjs'

const inputs = process.argv.slice(2)
if (inputs.length && inputs.length < 4)
  throw Error('Use no arguments or STOCK SHA CURRENT SHA [OLDER_APP...]')
const read = (path) => readFileSync(path)
const [stock, stockDigest, current, currentDigest, ...previous] = inputs
const evidence = inputs.length
  ? {
      stock: read(stock),
      stockDigest,
      current: read(current),
      currentDigest,
      previous: previous.map(read),
    }
  : null
if (evidence) audit(evidence.stock, stockDigest, evidence.current, currentDigest, evidence.previous)

process.umask(0o077)
const dir = mkdtempSync(join(tmpdir(), 'folio-lab-'))
const config = join(dir, 'test.json')
const { publicKey, privateKey } = generateKeyPairSync('ed25519')
const pins = {
  publicKey: publicKey.export({ format: 'pem', type: 'spki' }),
  host: 'updates.test.invalid',
  revision: 65535,
  boot: evidence ? sha(evidence.current.subarray(0, 0x8000)) : '11'.repeat(32),
  resources: evidence ? sha(evidence.current.subarray(0x7f0000, 0xfd0000)) : '22'.repeat(32),
}
try {
  writeFileSync(config, JSON.stringify(pins))
  const version = '1.6.0'
  const lab = 'out/core/ab-lab/'
  execFileSync('python', ['core/ota/build_lab.py', config, version], { stdio: 'inherit' })
  const release = pack(pins, version, read(lab + 'LAB-ONLY-' + version + '.bin'), privateKey)
  for (const [name, bytes] of Object.entries(release)) writeFileSync(join(dir, name), bytes)
  if (evidence) console.log(rehearse(evidence, pins, read(lab + '.pio/build/daily/partitions.bin'), release))
  execFileSync(process.execPath, ['--test', 'core/test/release-preflight.mjs', 'core/test/ota.mjs'], {
    stdio: 'inherit',
    env: { ...process.env, FOLIO_LAB_FIXTURE: dir },
  })
} finally {
  rmSync(dir, { recursive: true, force: true })
}
