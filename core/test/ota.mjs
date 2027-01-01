import assert from 'node:assert/strict'
import test, { after } from 'node:test'
import { generateKeyPairSync, sign } from 'node:crypto'
import { execFileSync } from 'node:child_process'
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { tmpdir } from 'node:os'
import { fileURLToPath } from 'node:url'
import { binding, header, pack, sha, slot } from '../ota/kit.mjs'

const dir = mkdtempSync(join(tmpdir(), 'folio-ota-'))
after(() => rmSync(dir, { recursive: true, force: true }))
const src = fileURLToPath(new URL('../src', import.meta.url))
const bin = join(dir, 'test')
const sodium =
  process.env.SODIUM_PREFIX ||
  (existsSync('/opt/homebrew/opt/libsodium') ? '/opt/homebrew/opt/libsodium' : '/usr')
execFileSync('c++', [
  '-std=c++20',
  '-Wall',
  '-Wextra',
  '-Werror',
  '-O1',
  '-g',
  '-fsanitize=address,undefined',
  '-fno-sanitize-recover=all',
  '-I' + src,
  '-I' + sodium + '/include',
  '-L' + sodium + '/lib',
  fileURLToPath(new URL('ota-policy.cpp', import.meta.url)),
  '-lsodium',
  '-o',
  bin,
])
const { publicKey, privateKey } = generateKeyPairSync('ed25519')
const cfg = {
  host: 'updates.test.invalid',
  revision: 65535,
  boot: '10'.repeat(32),
  resources: '20'.repeat(32),
  publicKey: publicKey.export({ format: 'pem', type: 'spki' }),
}

function fixture(tag = binding(cfg).tag, identity = '1.6.0') {
  const body = Buffer.alloc(12336)
  body[0] = 0xe9
  body[1] = 1
  body[12] = 9
  body[23] = 1
  body.writeUInt32LE(12288, 28)
  body.writeUInt32LE(0xabcd5432, 32)
  body.write('FolioCore/' + identity + '/x4c/daily', 64)
  body.write(tag, 128)
  body[body.length - 1] = body.subarray(32, 12320).reduce((v, b) => v ^ b, 0xef)
  return Buffer.concat([body, Buffer.from(sha(body), 'hex')])
}
const release = pack(cfg, '1.6.0', fixture(), privateKey)
function run(parts, mode = 'pass', config = cfg) {
  const { tag, publicBytes } = binding(config)
  const files = [publicBytes, parts.manifest, parts.signature, parts.image].map((b, i) => {
    const path = join(dir, String(i))
    writeFileSync(path, b)
    return path
  })
  execFileSync(bin, [...files, tag, '1.5.7', '1.6.0', mode])
}
function custom(m, image = release.image) {
  const manifest = Buffer.from(m)
  return { manifest, image, signature: sign(null, manifest, privateKey) }
}

test('the actual C++ verifier accepts Node signatures and protects each install and trial boundary', () => {
  run(release)
  assert.throws(() => pack(cfg, '1.6.1', fixture(), privateKey))
  assert.throws(() => pack(cfg, '1.6.0', fixture('other'), privateKey))
  assert.throws(() => pack(cfg, '1.6.0', fixture(), generateKeyPairSync('ed25519').privateKey))
})
test('wrong target, old versions, extra fields, size and even signed malformed text are refused', () => {
  const text = release.manifest.toString()
  for (const patch of [
    { board: 'x4pro' },
    { profile: 'paper' },
    { version: '1.6.0-dev' },
    { version: '1.05.2' },
    { version: '1.5.6' },
    { version: '1.2' },
    { version: '1.1000000.0' },
    { bytes: slot + 1 },
    { bytes: 0 },
    { url: 'https://other.invalid/' },
    { sha256: 'a'.repeat(63) },
  ])
    run(custom(JSON.stringify({ ...JSON.parse(text), ...patch })), 'reject')
  for (const bad of [
    text + '\n',
    text + '\0',
    text.slice(0, -1),
    text.replace('{', '{"bytes":1,'),
    text.replace('"bytes":', '"bytes":0'),
    'x'.repeat(257),
  ])
    run(custom(bad), 'reject')
  run({ ...release, signature: Buffer.alloc(63) }, 'reject')
})
test('a signed digest cannot authorise an incompatible ESP image', () => {
  const wrongChip = fixture(),
    brokenFooter = fixture()
  wrongChip[12] = 5
  brokenFooter[brokenFooter.length - 33] ^= 1
  for (const image of [fixture('another-layout'), fixture(undefined, '1.7.0'), wrongChip, brokenFooter]) {
    run(custom(JSON.stringify({ ...JSON.parse(release.manifest), sha256: sha(image) }), image), 'bad-image')
  }
})
test('unqualified or unpinned hardware fails before compiling', () => {
  assert.match(header(cfg), /FolioAB1\//)
  for (const change of [
    { host: 'http://example.org' },
    { host: 'other.org' },
    { revision: 1 },
    { boot: '00'.repeat(32) },
    { resources: null },
    { revision: -1 },
    { publicKey: '-----' },
  ])
    assert.throws(() => header({ ...cfg, ...change }))
})
if (process.env.FOLIO_LAB_FIXTURE)
  test('cross-compiled application uses the same host and reader policy', () => {
    const read = (name) => readFileSync(join(process.env.FOLIO_LAB_FIXTURE, name))
    const pins = JSON.parse(read('test.json'))
    assert.ok(pins.host.endsWith('.invalid') && pins.revision === 65535)
    run({ manifest: read('manifest'), signature: read('signature'), image: read('image') }, 'pass', pins)
  })
