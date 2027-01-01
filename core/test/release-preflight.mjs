import assert from 'node:assert/strict'
import test from 'node:test'
import { createHash, generateKeyPairSync, sign } from 'node:crypto'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, rmSync, symlinkSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { inspectBackup, verifyPackage } from '../tools/release-preflight.mjs'

const { publicKey: key, privateKey } = generateKeyPairSync('ed25519')
const pem = k => k.export({ format: 'pem', type: 'spki' })
const publicKey = pem(key)
const digest = d => createHash('sha256').update(d).digest()
const hash = d => digest(d).toString('hex')

// Synthetic framing only. Never create a bootable image or write a private key.
function image(version = '1.5.0', profile = 'daily') {
  const b = Buffer.alloc(304)
  b[0] = 0xe9
  b[1] = 1
  b[12] = 9
  b[23] = 1
  b.writeUInt32LE(256, 28)
  b.writeUInt32LE(0xabcd5432, 32)
  b.write('FolioCore/' + version + '/x4c/' + profile, 64)
  b[303] = b.subarray(32, 288).reduce((v, c) => v ^ c, 0xef)
  return Buffer.concat([b, digest(b)])
}

function fixture(changes = {}, bytes = image(), transform = s => s) {
  const manifest = Buffer.from(transform(JSON.stringify({
    format: 'folio.release/1', board: 'x4c', profile: 'daily', version: '1.5.0',
    bytes: bytes.length, sha256: hash(bytes), ...changes,
  })))
  return { publicKey, profile: 'daily', installed: '1.4.9-dev', manifest,
    signature: sign(null, manifest, privateKey), image: bytes }
}
const blocked = (...args) => assert.throws(() => verifyPackage(...args), /./)

test('signed package verifies against the pinned key, never authorises installation', () => {
  const good = fixture()
  const status = verifyPackage(good)
  assert.equal(status.packageVerified, true)
  assert.equal(status.otaEligible, false)
  assert.equal(verifyPackage({ ...good, installed: '1.4.100' }).version, '1.5.0')
  blocked({ ...good, publicKey: pem(generateKeyPairSync('ed25519').publicKey) })
  blocked({ ...good, publicKey: pem(generateKeyPairSync('ed448').publicKey) })
  blocked({ ...good, signature: Buffer.alloc(64) })
  blocked({ ...good, manifest: Buffer.concat([good.manifest, Buffer.from(' ')]) })
  blocked({ ...good, image: image('1.5.1') })
})

test('even signed mismatches, duplicate keys and same-version reinstalls fail', () => {
  for (const patch of [{ board: 'x4pro' }, { profile: 'paper' }, { format: 'other' },
    { version: '1.5.0-dev' }, { version: '1.6.0' }, { version: '01.5.0' },
    { bytes: 64 }, { url: 'https://example.invalid/' }]) blocked(fixture(patch))
  blocked(fixture({}, image(), s => s.replace('{', '{"board":"other",')))
  for (const installed of ['1.5.0', '1.5.0-dev', '1.10.0', '2.0.0', '', 'broken'])
    blocked({ ...fixture(), installed })
  blocked({ ...fixture(), profile: 'paper' })
  blocked(fixture({}, image('1.5.0-dev')))
  blocked(fixture({}, image('1.5.0', 'paper')))
})

test('a newer 1.5.2 development image remains ineligible even with a matching signature', () => {
  const installed = '1.5.0-dev'
  const version = '1.5.2-dev'
  blocked({ ...fixture({ version }, image(version)), installed })
  blocked({ ...fixture({ version: '1.5.1' }, image(version)), installed })
  const stable = fixture({ version: '1.5.1' }, image('1.5.1'))
  assert.equal(verifyPackage({ ...stable, installed }).otaEligible, false)
  blocked({ ...stable, installed: version })
})

test('malformed headers, footer, digest and extra bytes fail even with a valid signature', () => {
  for (const offset of [0, 1, 12, 23, 28, 32, 289, 303, 315]) {
    const bad = image()
    bad[offset] ^= 1
    blocked(fixture({}, bad))
  }
  blocked(fixture({}, Buffer.concat([image(), Buffer.alloc(1)])))
  blocked(fixture({}, image().subarray(0, 14)))
  blocked(fixture({}, Buffer.alloc(0x7e0001)))
})

// Known Classic table, never a dump from an owner's reader.
function backup() {
  const b = Buffer.alloc(0x1000000, 255)
  Buffer.from([
    'aa50010200900000005000006e76730000000000000000000000000000000000',
    'aa50010000e00000002000006f74616461746100000000000000000000000000',
    'aa5000100000010000007e006170703000000000000000000000000000000000',
    'aa50001100007f0000007e006170703100000000000000000000000000000000',
    'aa5001820000fd00004001007370696666730000000000000000000000000000',
    'aa5001030040fe0000c00100636f726564756d70000000000000000000000000',
    'ebebffffffffffffffffffffffffffffcdf6c703ad3f5cfd62194feec63a1c58',
  ].join(''), 'hex').copy(b, 0x8000)
  image().copy(b, 0x10000)
  return b
}

test('XTSF, empty, interrupted and intact second slots all stay ineligible', () => {
  const b = backup()
  for (const [data, description] of [
    [Buffer.alloc(0), 'erased'], [Buffer.from('XTSF'), 'factory resource (XTSF)'],
    [image().subarray(0, 100), 'unknown or damaged data'], [image(), 'application'],
    [Buffer.concat([image(), Buffer.alloc(1)]), 'application with other data'],
  ]) {
    data.copy(b, 0x7f0000)
    const report = inspectBackup(b, hash(b))
    assert.equal(report.app0, 'application')
    assert.equal(report.app1, description)
    assert.equal(report.otaEligible, false)
  }
  assert.throws(() => inspectBackup(b, 'incorrect'), /digest/)
  b[0x8044] ^= 1
  assert.throws(() => inspectBackup(b, hash(b)), /table/)
})

test('CLI exit codes distinguish package checks, malformed inputs and blocked readers', () => {
  const dir = mkdtempSync(join(tmpdir(), 'folio-preflight-'))
  const run = (...args) => spawnSync(process.execPath, [
    fileURLToPath(new URL('../tools/release-preflight.mjs', import.meta.url)), ...args,
  ], { cwd: dir, encoding: 'utf8' })
  try {
    const files = fixture()
    for (const key of ['publicKey', 'manifest', 'image', 'signature'])
      writeFileSync(join(dir, key), files[key])
    const args = ['verify', 'publicKey', 'daily', '1.4.0', 'manifest', 'signature']
    const good = run(...args, 'image')
    assert.equal(good.status, 0, good.stderr)
    assert.equal(JSON.parse(good.stdout).otaEligible, false)
    symlinkSync('image', join(dir, 'linked'))
    assert.equal(run(...args, 'linked').status, 1)
    const b = backup()
    b.write('XTSF', 0x7f0000)
    writeFileSync(join(dir, 'fixture'), b)
    const blocked = run('inspect', 'fixture', hash(b))
    assert.equal(blocked.status, 2, blocked.stderr)
    assert.equal(JSON.parse(blocked.stdout).otaEligible, false)
    assert.equal(run('inspect', 'fixture', 'incorrect').status, 1)
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
})

test('split rehearsal refuses unidentified bytes, an altered boot record or a changed resource area', async () => {
  const { audit } = await import('../ota/kit.mjs')
  const { crc32 } = await import('node:zlib')
  const stock = backup()
  stock.write('XTSF', 0x7f0000)
  for (const [p, seq] of [[0xe000, 3], [0xf000, 2]]) {
    stock.writeUInt32LE(seq, p)
    stock.writeUInt32LE(2, p + 24)
    stock.writeUInt32LE(crc32(stock.subarray(p, p + 4), 0xffffffff), p + 28)
  }
  const current = Buffer.from(stock)
  image('1.5.7-dev').copy(current, 0x10000)
  const recorded = hash(stock)
  const inspect = () => audit(stock, recorded, current, hash(current))
  assert.equal(inspect().otaEligible, false)
  for (const offset of [0x400000, 0x3fffff, 0xe018, 0xf01c, 0x7f0100, 0x4000, 0x8012]) {
    current[offset] ^= 1
    assert.throws(inspect)
    current[offset] ^= 1
  }
})
