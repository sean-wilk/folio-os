// SPDX-License-Identifier: GPL-3.0-only
// Offline policy only. The caller verifies the board, ROM and signed release.
// A plan describes expected bytes. It never selects a device or writes flash.
const FLASH = 0x1000000
const START = 0x10000
const LIMIT = 0x7f0000
const SLOT = LIMIT - START
const BLOCK = 16384
const TABLE = '601dfe32ceb78f9bf441fdec3047291a65bce575f41396d8555ca446f173ebef'
const hash = value => typeof value === 'string' && /^[0-9a-f]{64}$/.test(value)
const encode = value => new TextEncoder().encode(value)
const prefix = encode('FolioCore/')
const versionPattern = /^(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})(?:-public-dev|-dev)?$/

class Refused extends Error {}
function check(ok, message) {
  if (!ok) throw new Refused(message)
}

function full(bytes) {
  check(bytes instanceof Uint8Array && bytes.length === FLASH, 'Expected a full 16 MiB read.')
  return bytes
}

function equal(a, b) {
  if (a.length !== b.length) return false
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false
  return true
}

async function digest(bytes) {
  return new Uint8Array(await crypto.subtle.digest('SHA-256', bytes))
}

export async function sha256(bytes) {
  return Array.from(await digest(bytes), n => n.toString(16).padStart(2, '0')).join('')
}

// Match zlib.crc32(record[:4], 0xffffffff) in folio-install.py.
function bootCrc(record) {
  let crc = 0
  for (let i = 0; i < 4; i++) {
    crc ^= record[i]
    for (let bit = 0; bit < 8; bit++) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0)
  }
  return ~crc >>> 0
}

async function layout(bytes) {
  full(bytes)
  check(bytes[0] === 0xe9 && bytes[12] === 9 && bytes[13] === 0, 'Unknown bootloader.')
  check(await sha256(bytes.subarray(0x8000, 0x8c00)) === TABLE, 'Unrecognised Classic partition table.')
  check(equal(bytes.subarray(LIMIT, LIMIT + 4), encode('XTSF')), 'Missing XTSF factory resource.')
  let last = 0
  for (const offset of [0xe000, 0xf000]) {
    const sector = bytes.subarray(offset, offset + 4096)
    if (sector.every(x => x === 255)) continue
    const record = new DataView(sector.buffer, sector.byteOffset, sector.byteLength)
    const seq = record.getUint32(0, true)
    const state = record.getUint32(24, true)
    check(seq > 0 && seq < 0xffffffff && (state === 2 || state === 0xffffffff) &&
      record.getUint32(28, true) === bootCrc(sector), 'Unsafe or damaged boot record.')
    last = Math.max(last, seq)
  }
  check(!last || last % 2 === 1, 'The Classic is set to start in a different slot.')
}

// Parse only the active application. Old bytes after a shorter update may
// contain valid-looking markers from another release and must be ignored.
async function appLength(bytes) {
  check(bytes.length >= 32 && bytes.length <= SLOT && bytes[0] === 0xe9 &&
    bytes[1] > 0 && bytes[1] <= 16 && bytes[12] === 9 && bytes[13] === 0 && bytes[23] === 1,
    'Expected an ESP32-S3 application with an embedded digest.')
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  let pos = 24, checksum = 0xef
  for (let i = 0; i < bytes[1]; i++) {
    check(pos + 8 <= bytes.length, 'Incomplete application header.')
    const length = view.getUint32(pos + 4, true)
    pos += 8
    check(length % 4 === 0 && pos + length <= bytes.length, 'Invalid application segment.')
    if (!i) check(length >= 256 && view.getUint32(pos, true) === 0xabcd5432, 'Missing application descriptor.')
    for (let j = 0; j < length; j++) checksum ^= bytes[pos + j]
    pos += length
  }
  const end = (pos | 15) + 1
  check(end + 32 <= bytes.length && bytes.subarray(pos, end - 1).every(b => b === 0) &&
    bytes[end - 1] === checksum, 'Invalid application checksum.')
  check(equal(await digest(bytes.subarray(0, end)), bytes.subarray(end, end + 32)), 'Invalid embedded digest.')
  return end + 32
}

function identity(image) {
  const unknown = { version: null, profile: null }
  let found = -1
  for (let i = image.indexOf(prefix[0]); i >= 0; i = image.indexOf(prefix[0], i + 1)) {
    if (!equal(image.subarray(i, i + prefix.length), prefix)) continue
    if (found >= 0 || i < 32) return unknown
    found = i + prefix.length
  }
  if (found < 0) return unknown
  const end = image.indexOf(0, found)
  if (end < 0 || end - found > 48) return unknown
  const text = String.fromCharCode(...image.subarray(found, end))
  const marker = /^([^/]+)\/x4c\/(daily|paper)$/.exec(text)
  if (!marker || !versionPattern.test(marker[1])) return unknown
  return { version: marker[1], profile: marker[2] }
}

export async function inspect(bytes) {
  await layout(bytes)
  const slot = bytes.subarray(START, LIMIT)
  const app = slot.subarray(0, await appLength(slot))
  return {
    ...identity(app),
    appSha256: await sha256(app),
    appBytes: app.length,
    sha256: await sha256(bytes),
  }
}

export async function capture(device, first, second) {
  check(hash(device), 'Cannot identify this Classic.')
  check(equal(full(first), full(second)) && first.buffer !== second.buffer,
    'Two independent reads must match. Check USB and try again.')
  const bytes = new Uint8Array(first)
  const info = await inspect(bytes)
  const manifest = { format: 'folio.usb/1', device, sha256: info.sha256 }
  return { manifest, info, bytes }
}

export async function verifyBackup(device, manifest, bytes) {
  check(hash(device) && manifest?.format === 'folio.usb/1' && manifest.device === device &&
    hash(manifest.sha256), 'Choose the verified backup for this Classic.')
  const info = await inspect(bytes)
  check(info.sha256 === manifest.sha256, 'Backup checksum mismatch. Use an intact copy.')
  return info
}

function versionCode(value) {
  const match = typeof value === 'string' && versionPattern.exec(value)
  check(match, 'Unknown version.')
  return (BigInt(match[1]) * 1000000n + BigInt(match[2])) * 1000000n + BigInt(match[3])
}

function plan(current, payload) {
  const expected = new Uint8Array(current)
  expected.set(payload, START)
  return { offset: START, payload, expected }
}

// Only pass release metadata returned by the independent signature verifier.
// A matching checksum is a consistency check, never proof of provenance.
export async function planUpdate({ device, manifest, backup, current, image, release, factoryHash }) {
  check(release?.format === 'folio.release/1' && release.board === 'x4c' &&
    ['paper', 'daily'].includes(release.profile), 'Choose a release for the X4 Classic.')
  check(image instanceof Uint8Array && image.length > 0 && image.length <= SLOT &&
    release.bytes === image.length && hash(release.sha256), 'Invalid release size or checksum.')
  const { profile, version, sha256: expectedHash } = release
  const app = new Uint8Array(image)
  // Snapshot before asynchronous checks. The transfer buffer never aliases
  // the supplied backup, live read, candidate image or expected readback.
  check(equal(full(backup), full(current)), 'The reader has changed. Make a new backup.')
  const original = new Uint8Array(backup)
  const info = await verifyBackup(device, manifest, original)
  // Only the simulator supplies a factory hash, pinned outside the backup and
  // release. Never treat an unrecognised application as a new reader.
  const firstInstall = !info.profile && info.appSha256 === factoryHash
  check(firstInstall || profile === info.profile, 'Updates require the same recognised Folio edition.')
  check(versionCode(version) > (firstInstall ? 0n : versionCode(info.version)) && !version.includes('-'),
    'Choose a newer stable release.')
  check(await sha256(app) === expectedHash, 'Release checksum mismatch.')
  check(await appLength(app) === app.length, 'Extra bytes after the application.')
  const embedded = identity(app)
  check(embedded.version === version && embedded.profile === profile, 'Application and release do not match.')

  const size = Math.ceil(app.length / BLOCK) * BLOCK
  check(size <= SLOT, 'The application would overwrite factory resources.')
  const payload = original.slice(START, START + size)
  payload.set(app)
  const record = { device, backup: info.sha256, bytes: size, installed: await sha256(payload) }
  return { ...plan(original, payload), record, firstInstall }
}

export async function planRestore({ device, manifest, backup, current, record }) {
  const original = new Uint8Array(full(backup))
  const live = new Uint8Array(full(current))
  const size = record?.bytes
  check(record?.device === device && record?.backup === manifest?.sha256 &&
    Number.isInteger(size) && size > 0 && size <= SLOT && size % BLOCK === 0 &&
    hash(record.installed), 'Missing or invalid install record.')
  const installed = record.installed
  await verifyBackup(device, manifest, original)
  await layout(live)
  const end = START + size
  check(equal(live.subarray(0, 0x9000), original.subarray(0, 0x9000)) &&
    equal(live.subarray(end, 0xfd0000), original.subarray(end, 0xfd0000)),
    'Boot, partition table, application tail or factory resources changed. Stop and seek recovery help.')
  const payload = original.slice(START, end)
  const present = live.subarray(START, end)
  check(!equal(present, payload), 'The original application is already present.')
  if (await sha256(present) !== installed) {
    // Recover a torn write, but never overwrite a different valid app.
    try {
      await appLength(live.subarray(START, LIMIT))
    } catch (error) {
      if (error instanceof Refused) return plan(live, payload)
      throw error
    }
    throw new Refused('A different valid application is installed.')
  }
  return plan(live, payload)
}

export async function verifyReadback(expected, actual) {
  check(equal(full(expected), full(actual)), 'Verification failed. Keep the cable attached and follow USB recovery.')
  return true
}
