// SPDX-License-Identifier: GPL-3.0-only
// Run with node --test installer/policy.test.mjs. No USB or network access.
import assert from 'node:assert/strict'
import test from 'node:test'
import {
  capture, inspect, planRestore, planUpdate, sha256, verifyBackup, verifyReadback,
} from './policy.mjs'
import { syntheticFixture, syntheticImage } from './synthetic.mjs'

const START = 0x10000, LIMIT = 0x7f0000, BLOCK = 16384
const other = 'ab'.repeat(32)
const fixture = await syntheticFixture()
const { device, current, image, release } = fixture
const { manifest, bytes: backup } = await capture(device, current, current.slice())
const args = { ...fixture, manifest, backup }
const update = await planUpdate(args)
const restore = { ...args, current: update.expected, record: update.record }

async function candidate(image, metadata = {}) {
  return { ...args, image, release: { ...release, bytes: image.length, sha256: await sha256(image), ...metadata } }
}

test('two independent matching reads and a device-bound, Python-compatible backup', async () => {
  const info = await verifyBackup(device, JSON.parse(JSON.stringify(manifest)), backup)
  assert.equal(info.profile, 'daily')
  assert.equal(info.version, '1.5.7-dev')
  assert.equal(info.appBytes, 336)
  assert.equal(info.appSha256, await sha256(current.subarray(START, START + 336)))
  assert.deepEqual(manifest, { format: 'folio.usb/1', device, sha256: info.sha256 })
  await assert.rejects(verifyBackup(other, manifest, backup), /this Classic/)
  await assert.rejects(verifyBackup(device, { ...manifest, format: 'other' }, backup))
  await assert.rejects(verifyBackup(device, { ...manifest, sha256: other }, backup))
  await assert.rejects(capture('', current, current.slice()))
  await assert.rejects(capture(device, current, current.subarray()), /independent/)
  await assert.rejects(capture(device, current, current.subarray(1)), /16 MiB/)
  const changed = current.slice()
  changed[0x9000] ^= 1
  await assert.rejects(capture(device, current, changed), /independent/)
  await assert.rejects(planUpdate({ ...args, current: changed }), /changed/)
})

test('Classic table, XTSF, image and both app0 boot records must agree', async () => {
  const bytes = current.slice()
  for (const pos of [0, 12, 0x8000, LIMIT, START, START + 32, START + 42, START + 335]) {
    bytes[pos] ^= 1
    await assert.rejects(inspect(bytes))
    bytes[pos] ^= 1
  }
  // Values from zlib.crc32(littleEndianSequence, 0xffffffff) in the Python installer.
  function record(offset, seq, state, crc) {
    const view = new DataView(bytes.buffer)
    view.setUint32(offset, seq, true)
    view.setUint32(offset + 24, state, true)
    view.setUint32(offset + 28, crc, true)
  }
  record(0xe000, 1, 2, 0x4743989a)
  record(0xf000, 2, 2, 0x55f63774)
  await assert.rejects(inspect(bytes), /different slot/)
  record(0xe000, 3, 2, 0xed4a5011)
  assert.equal((await inspect(bytes)).profile, 'daily')
  for (const state of [0, 1, 3, 4]) {
    record(0xf000, 2, state, 0x55f63774)
    await assert.rejects(inspect(bytes), /boot record/)
  }
  record(0xf000, 2, 2, 0)
  await assert.rejects(inspect(bytes), /boot record/)
})

test('reject wrong editions, unknown identities, development releases and same or earlier versions', async () => {
  for (const patch of [{ format: 'another' }, { board: 'x4pro' }, { sha256: other }, { bytes: 1 },
    { profile: 'paper' }, { version: '1.6.1' }]) {
    await assert.rejects(planUpdate({ ...args, release: { ...release, ...patch } }))
  }
  for (const version of ['1.5.7', '1.4.21', '1.6.0-public-dev', '1.6.0-dev', '1.06.0']) {
    await assert.rejects(planUpdate(await candidate(await syntheticImage(version, 'daily'), { version })))
  }
  for (const edition of ['pro', 'paper', 'daily\0FolioCore/1.6.0/x4c/daily']) {
    await assert.rejects(planUpdate(await candidate(await syntheticImage('1.6.0', edition))))
  }
  const unknown = current.slice()
  unknown.set(await syntheticImage('1.4.0', 'other'), START)
  const b = await capture(device, unknown, unknown.slice())
  assert.equal(b.info.profile, null)
  await assert.rejects(planUpdate({ ...args, current: unknown, backup: b.bytes, manifest: b.manifest }))
})

test('even a matching package checksum cannot excuse damaged framing, a digest error or trailing bytes', async () => {
  for (const pos of [0, 1, 12, 23, 28, 30, 32, 89, 299, 303, 335]) {
    const broken = image.slice()
    broken[pos] ^= 1
    await assert.rejects(planUpdate(await candidate(broken)))
  }
  for (const length of [0, 127, image.length - 1, image.length + 1, LIMIT - START + 1]) {
    const bytes = new Uint8Array(length)
    bytes.set(image.subarray(0, length))
    await assert.rejects(planUpdate(await candidate(bytes)))
  }
})

test('upgrade a public development build by numeric version, keeping Paper and the aligned block tail', async () => {
  const live = current.slice()
  live.set(await syntheticImage('1.6.0-public-dev', 'paper'), START)
  live.set(await syntheticImage('1.0.0', 'daily'), START + 1024)
  const b = await capture(device, live, live.slice())
  assert.equal(b.info.version, '1.6.0-public-dev')
  const release = await candidate(await syntheticImage('1.10.0', 'paper', BLOCK), { version:'1.10.0', profile:'paper' })
  const result = await planUpdate({ ...release, current: live, backup: b.bytes, manifest: b.manifest })
  assert.equal(result.payload.length, 2 * BLOCK)
  assert.equal((await inspect(result.expected)).version, '1.10.0')
  assert.equal((await inspect(result.expected)).profile, 'paper')
})

test('preserve all bytes outside the new image and require complete readback', async () => {
  const { offset, expected, payload, record } = update
  assert.equal(offset, START)
  assert.equal(payload.length, BLOCK)
  assert.notEqual(payload.buffer, expected.buffer)
  assert.deepEqual(record, { device, backup: manifest.sha256, bytes: BLOCK, installed: await sha256(payload) })
  const flash = current.slice()
  flash.set(payload, offset)
  assert.equal(await verifyReadback(expected, flash), true)
  assert.deepEqual(flash.subarray(0, START), current.subarray(0, START))
  assert.deepEqual(flash.subarray(START, START + image.length), image)
  assert.deepEqual(flash.subarray(START + image.length), current.subarray(START + image.length))
  await assert.rejects(verifyReadback(expected, flash.subarray(1)))
  for (const offset of [0, 0x9000, START, START + BLOCK - 1, LIMIT + 9, flash.length - 1]) {
    flash[offset] ^= 1
    await assert.rejects(verifyReadback(expected, flash))
    flash[offset] ^= 1
  }
})

test('restore full and interrupted transfers without clobbering subsequent settings', async () => {
  const live = update.expected.slice()
  live[0x9000] ^= 1
  for (const torn of [false, true]) {
    if (torn) live.fill(0xff, START, START + 100)
    const result = await planRestore({ ...restore, current: live })
    assert.equal(result.offset, START)
    assert.deepEqual(result.payload, current.subarray(START, START + BLOCK))
    const wanted = current.slice()
    wanted[0x9000] ^= 1
    assert(await verifyReadback(result.expected, wanted))
  }
})

test('refuse stale or unrelated restore records, a different valid app, and damaged resources', async () => {
  for (const patch of [{ bytes: 0 }, { bytes: BLOCK + 1 }, { bytes: LIMIT }, { device: other },
    { backup: other }, { installed: 'bad' }, { installed: other }]) {
    await assert.rejects(planRestore({ ...restore, record: { ...update.record, ...patch } }))
  }
  await assert.rejects(planRestore({ ...restore, device: other }))
  await assert.rejects(planRestore({ ...restore, current }), /already present/)
  const live = update.expected.slice()
  for (const position of [8, 0x8000, START + BLOCK, LIMIT + 5]) {
    live[position] ^= 1
    await assert.rejects(planRestore({ ...restore, current: live }))
    live[position] ^= 1
  }
  live.set(await syntheticImage('1.7.0', 'daily'), START)
  await assert.rejects(planRestore({ ...restore, current: live }), /different valid/)
})
