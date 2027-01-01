// Offline lab tooling. No serial, network, account or deployment access.
import { createHash, createPublicKey, sign } from 'node:crypto'
import { mkdirSync, readFileSync, writeFileSync, statSync } from 'node:fs'
import { crc32 } from 'node:zlib'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'
import { verifyPackage, inspectBackup, appLength } from '../tools/release-preflight.mjs'

export const slot = 0x3f0000
export const tableHash = 'e9e84b28529c91e809f8dd4072c6f887848b6d2ce9ae17faa750bd7fed75cd34'
export const sha = (b) => createHash('sha256').update(b).digest('hex')
const requireThat = (ok, why) => {
  if (!ok) throw Error(why)
}
const hex = (s) => typeof s === 'string' && /^[a-f0-9]{64}$/.test(s) && !/^0+$/.test(s)
const raw = (b) => Array.from(b).join(',')
const erased = (b) => b.every((x) => x === 255)
const start = 0x10000,
  second = 0x400000,
  factory = 0x7f0000,
  end = 0xfd0000

export function binding(config) {
  const { host, revision, boot, resources, publicKey } = config
  requireThat(
    typeof host === 'string' &&
      host.length <= 130 &&
      /^(?:[a-z0-9][a-z0-9-]{0,61}[a-z0-9]\.)+[a-z]{2,24}$/.test(host),
    'Use a dedicated TLS host',
  )
  const fixture = host.endsWith('.invalid') && revision === 65535
  requireThat(
    Number.isInteger(revision) &&
      revision >= 0 &&
      revision <= 65535 &&
      hex(boot) &&
      hex(resources) &&
      (fixture || (config.testedRollback === true && config.testedUsbRecovery === true)),
    'Require exact hardware pins and documented rollback and USB recovery trials',
  )
  const key = createPublicKey(publicKey)
  requireThat(
    key.asymmetricKeyType === 'ed25519' && key.export({ format: 'pem', type: 'spki' }) === publicKey,
    'Expected canonical Ed25519 public key',
  )
  const publicBytes = key.export({ format: 'der', type: 'spki' }).subarray(-32)
  const id = sha(JSON.stringify([tableHash, host, revision, boot, resources, publicKey]))
  return { tag: 'FolioAB1/' + id, publicBytes }
}

export function header(config) {
  const { tag, publicBytes } = binding(config)
  const array = (name, bytes) => 'inline constexpr uint8_t ' + name + '[32]={' + raw(bytes) + '};'
  return [
    '#pragma once',
    '#include <cstdint>',
    'namespace core::ota::pins {',
    'inline constexpr char Host[]="' + config.host + '";',
    'inline constexpr char Tag[]="' + tag + '";',
    'inline constexpr unsigned Revision=' + config.revision + ';',
    array('Key', publicBytes),
    array('Table', Buffer.from(tableHash, 'hex')),
    array('Boot', Buffer.from(config.boot, 'hex')),
    array('Resources', Buffer.from(config.resources, 'hex')),
    '}',
    '',
  ].join('\n')
}

function bound(image, config) {
  const needle = Buffer.from(binding(config).tag + '\0')
  requireThat(image.indexOf(needle) >= 32 && image.length <= slot, 'Unknown update build or image too large')
}
export function pack(config, version, image, privateKey) {
  bound(image, config)
  const manifest = Buffer.from(
    JSON.stringify({
      format: 'folio.release/1',
      board: 'x4c',
      profile: 'daily',
      version,
      bytes: image.length,
      sha256: sha(image),
    }),
  )
  const signature = sign(null, manifest, privateKey)
  const bundle = { manifest, signature, image }
  verifyPackage({ publicKey: config.publicKey, profile: 'daily', installed: '1.5.999999', ...bundle })
  return bundle
}

// Prove the proposed second bank is fully accounted for. Fold recognised old
// application images over the factory dump in flash order, including erased sector tails.
export function audit(stock, stockDigest, current, currentDigest, previous = []) {
  for (const [file, digest] of [
    [stock, stockDigest],
    [current, currentDigest],
  ]) {
    const check = inspectBackup(file, digest)
    requireThat(
      check.app1 === 'factory resource (XTSF)' &&
        check.app0.startsWith('application') &&
        erased(file.subarray(0x8c00, 0x9000)),
      'Not a known pre-migration Classic',
    )
  }
  const original = stock.subarray(start, factory)
  requireThat(erased(original.subarray(appLength(original))), 'Unknown factory application tail')
  const restored = Buffer.from(original)
  for (const image of previous) {
    requireThat(image.length <= restored.length && appLength(image) === image.length, 'Invalid earlier image')
    image.copy(restored)
    restored.fill(255, image.length, Math.ceil(image.length / 4096) * 4096)
  }
  requireThat(
    current.subarray(second, factory).equals(restored.subarray(slot)),
    'Unidentified data in proposed second slot',
  )
  requireThat(
    current.subarray(0, 0x9000).equals(stock.subarray(0, 0x9000)) &&
      current.subarray(0xe000, start).equals(stock.subarray(0xe000, start)) &&
      current.subarray(factory, end).equals(stock.subarray(factory, end)),
    'Protected area changed',
  )
  const active = current.subarray(start, second)
  const length = appLength(active)
  requireThat(
    active.subarray(length).equals(restored.subarray(length, slot)),
    'Unidentified data after running image',
  )
  requireThat(active.subarray(0, length).includes('FolioCore/'), 'Unknown running application')
  // Only recognise the two confirmed records observed on the Classic. Never
  // infer that a bootloader implements rollback from this evidence.
  for (const [p, seq] of [
    [0xe000, 3],
    [0xf000, 2],
  ]) {
    requireThat(
      current.readUInt32LE(p) === seq &&
        current.readUInt32LE(p + 24) === 2 &&
        crc32(current.subarray(p, p + 4), 0xffffffff) === current.readUInt32LE(p + 28) &&
        erased(current.subarray(p + 32, p + 4096)),
      'Unknown boot state',
    )
  }
  return {
    currentBytes: length,
    slotBytes: slot,
    tailAccountedFor: true,
    preservesFactory: true,
    otaEligible: false,
    reason: 'Offline layout proof only. No USB migration authorised.',
  }
}

// Simulate the one-time layout change in memory. Only replace the two
// application banks and the table. No flashable aggregate is returned.
export function rehearse(evidence, config, table, release) {
  const { stock, stockDigest, current, currentDigest, previous } = evidence
  const report = audit(stock, stockDigest, current, currentDigest, previous)
  requireThat(
    sha(table) === tableHash &&
      sha(current.subarray(0, 0x8000)) === config.boot &&
      sha(current.subarray(factory, end)) === config.resources,
    'Hardware pin mismatch',
  )
  const { manifest, signature, image } = release
  bound(image, config)
  const marker = current
    .subarray(start, start + report.currentBytes)
    .toString('latin1')
    .match(/FolioCore\/([0-9.]+)(?:-public)?(-dev)?\/x4c\/daily\x00/)
  requireThat(marker, 'Expected Daily')
  verifyPackage({
    publicKey: config.publicKey,
    profile: 'daily',
    installed: marker[1],
    manifest,
    signature,
    image,
  })
  const staged = Buffer.from(current)
  for (const address of [second, start]) {
    staged.fill(255, address, address + slot)
    image.copy(staged, address)
    requireThat(staged.subarray(address, address + image.length).equals(image), 'Copy mismatch')
  }
  table.copy(staged, 0x8000)
  for (const [lo, hi] of [
    [0, 0x8000],
    [0x8c00, start],
    [factory, staged.length],
  ])
    requireThat(staged.subarray(lo, hi).equals(current.subarray(lo, hi)), 'Protected bytes changed')
  return { ...report, mirroredBytes: image.length, freePerSlot: slot - image.length }
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const [mode, ...args] = process.argv.slice(2)
  const read = (p) => readFileSync(p)
  const config = (p) => JSON.parse(read(p))
  if (mode === 'header' && args.length === 1) process.stdout.write(header(config(args[0])))
  else if (mode === 'pack' && args.length === 5) {
    const [pins, version, file, key, dest] = args
    requireThat((statSync(key).mode & 0o077) === 0, 'Protect the offline signing key')
    const b = pack(config(pins), version, read(file), read(key))
    mkdirSync(dest, { mode: 0o700 })
    for (const [name, bytes] of [
      ['release.json', b.manifest],
      ['release.sig', b.signature],
      [sha(b.image) + '.bin', b.image],
    ])
      writeFileSync(join(dest, name), bytes, { flag: 'wx' })
  } else if (mode === 'audit' && args.length >= 4) {
    const [stock, a, current, b, ...older] = args
    console.log(JSON.stringify(audit(read(stock), a, read(current), b, older.map(read))))
  } else
    throw Error(
      'Use header PINS, pack PINS VERSION APP SIGNING_KEY OUT or audit STOCK SHA BACKUP SHA [OLDER_APPS...]',
    )
}
