// Offline report only. Never import a flasher, open a port or select a boot slot here.
import { createHash, createPublicKey, verify } from 'node:crypto'
import { closeSync, constants, fstatSync, lstatSync, openSync, readSync } from 'node:fs'
import { pathToFileURL } from 'node:url'

const SLOT = 0x7e0000
const FLASH = 0x1000000
// SHA-256 of the first 3072 bytes of the Classic partition sector from both core builds.
const TABLE = '601dfe32ceb78f9bf441fdec3047291a65bce575f41396d8555ca446f173ebef'
const digest = (data) => createHash('sha256').update(data).digest()
const sha = (data) => digest(data).toString('hex')

class Rejected extends Error {}
function check(ok, reason) {
  if (!ok) throw new Rejected(reason)
}

// Bound untrusted inputs before allocating. No symlinks or device files.
function input(file, limit) {
  check(constants.O_NOFOLLOW && constants.O_NONBLOCK, 'Run on macOS or Linux')
  check(lstatSync(file).isFile(), "Expected a regular file")
  const fd = openSync(file, constants.O_RDONLY | constants.O_NOFOLLOW | constants.O_NONBLOCK)
  try {
    const stat = fstatSync(fd)
    check(stat.isFile() && stat.size > 0 && stat.size <= limit, 'Expected a bounded regular file')
    const buf = Buffer.alloc(stat.size)
    let n = 0
    while (n < buf.length) {
      const got = readSync(fd, buf, n, buf.length - n, null)
      check(got, 'Input shortened during read')
      n += got
    }
    check(!readSync(fd, Buffer.alloc(1), 0, 1, null), 'Input grew during read')
    return buf
  } finally {
    closeSync(fd)
  }
}

function version(value, current = false) {
  const pattern = /^(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})(-dev)?$/
  const parsed = typeof value === 'string' && pattern.exec(value)
  check(parsed && (current || !parsed[4]), 'Expected a stable release and a known installed version')
  return (BigInt(parsed[1]) * 1000000n + BigInt(parsed[2])) * 1000000n + BigInt(parsed[3])
}

// Validate the ESP32-S3 application framing used by core/build.py. This does
// not establish bootability, hardware identity or the bootloader's policy.
export function appLength(bytes) {
  check(bytes[0] === 0xe9 && bytes[1] > 0 && bytes[1] <= 16 && bytes[23] === 1 &&
    bytes.readUInt16LE(12) === 9, 'Expected an ESP32-S3 image with appended digest')
  let pos = 24, checksum = 0xef
  for (let i = 0; i < bytes[1]; i++) {
    check(pos + 8 <= bytes.length, 'Incomplete segment header')
    const length = bytes.readUInt32LE(pos + 4)
    pos += 8
    check(length % 4 === 0 && pos + length <= bytes.length, 'Invalid segment length')
    if (!i) check(length >= 256 && bytes.readUInt32LE(pos) === 0xabcd5432, 'Missing application descriptor')
    for (let j = 0; j < length; j++) checksum ^= bytes[pos + j]
    pos += length
  }
  const end = (pos | 15) + 1
  check(end + 32 <= bytes.length && bytes.subarray(pos, end - 1).every(b => b === 0) &&
    bytes[end - 1] === checksum, 'Invalid application footer')
  check(digest(bytes.subarray(0, end)).equals(bytes.subarray(end, end + 32)), 'Bad application digest')
  return end + 32
}

export function verifyPackage({ publicKey, profile, installed, manifest, signature, image }) {
  const key = createPublicKey(publicKey)
  check(key.asymmetricKeyType === 'ed25519' &&
    key.export({ type: 'spki', format: 'pem' }) === publicKey.toString('utf8'),
    'Expected an independently pinned Ed25519 SPKI public key')
  check(signature.length === 64 && manifest.length <= 1024 &&
    verify(null, manifest, key, signature), 'Release signature rejected')

  // Accept exactly one serialization. No unknown keys, duplicate names or extension fields.
  let parsed
  try { parsed = JSON.parse(manifest.toString('utf8')) } catch { throw new Rejected('Bad manifest JSON') }
  check(parsed?.board === 'x4c' && ['paper', 'daily'].includes(profile) && parsed.profile === profile,
    'Reader or profile mismatch')
  check(version(parsed.version) > version(installed, true), 'Refusing same or earlier version')
  check(image.length > 0 && image.length <= SLOT && parsed.bytes === image.length &&
    parsed.sha256 === sha(image), 'Release size or digest mismatch')
  const expected = { format: 'folio.release/1', board: 'x4c', profile,
    version: parsed.version, bytes: image.length, sha256: parsed.sha256 }
  check(Buffer.from(JSON.stringify(expected)).equals(manifest), 'Noncanonical release manifest')
  check(appLength(image) === image.length, 'Unexpected data after the application')
  const first = image.indexOf('FolioCore/')
  const marker = Buffer.from('FolioCore/' + parsed.version + '/x4c/' + profile + '\0')
  check(first >= 32 && image.indexOf('FolioCore/', first + 1) < 0 &&
    image.subarray(first, first + marker.length).equals(marker), 'Embedded release identity mismatch')
  return { packageVerified: true, ...expected, otaEligible: false,
    reason: 'Classic installation disabled. A verified package cannot establish recovery or a safe target.' }
}

function slot(bytes) {
  if (bytes.subarray(0, 4).equals(Buffer.from('XTSF'))) return 'factory resource (XTSF)'
  if (bytes.every(b => b === 255)) return 'erased'
  try {
    const length = appLength(bytes)
    return bytes.subarray(length).every(b => b === 255) ? 'application' : 'application with other data'
  } catch (e) {
    if (!(e instanceof Rejected)) throw e
    return 'unknown or damaged data'
  }
}

export function inspectBackup(bytes, recordedDigest) {
  check(bytes.length === FLASH && sha(bytes) === recordedDigest, 'Full backup size or recorded digest mismatch')
  check(sha(bytes.subarray(0x8000, 0x8c00)) === TABLE, 'Unrecognised Classic partition table')
  const app0 = slot(bytes.subarray(0x10000, 0x7f0000))
  const app1 = slot(bytes.subarray(0x7f0000, 0xfd0000))
  return { app0, app1, otaEligible: false,
    reason: [app0, app1].some(type => type.includes('XTSF'))
      ? 'Factory resources occupy an application slot. Preserve both slots.'
      : 'Backup alone cannot attest live boot state, board identity or independent recovery.' }
}

function main(args) {
  const [mode, ...files] = args
  if (mode === 'inspect' && files.length === 2) {
    console.log(JSON.stringify(inspectBackup(input(files[0], FLASH), files[1])))
    process.exitCode = 2 // Never signal that a reader is eligible.
  } else if (mode === 'verify' && files.length === 6) {
    const [key, profile, installed, json, sig, bin] = files
    console.log(JSON.stringify(verifyPackage({ publicKey: input(key, 512), profile, installed,
      manifest: input(json, 1024), signature: input(sig, 64), image: input(bin, SLOT) })))
  } else {
    throw new Rejected('Use verify PUBLIC.pem PROFILE INSTALLED MANIFEST.json SIGNATURE.bin IMAGE.bin or inspect FULL_BACKUP.bin RECORDED_SHA256')
  }
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  try { main(process.argv.slice(2)) } catch (e) {
    console.error(JSON.stringify({ otaEligible: false,
      reason: e instanceof Rejected ? e.message : 'Unable to read or parse input' }))
    process.exitCode = 1
  }
}
