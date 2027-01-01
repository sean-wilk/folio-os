// SPDX-License-Identifier: GPL-3.0-only
// No real ports, signed releases, backup files or network. Simulate the ROM
// below esptool-js chip detection, status parsing and flash preparation.
import test from 'node:test'
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { ESPLoader, Transport } from '@espressif/esptool-js'
import { connect } from './transport.mjs'
import { qualifiedConnect } from './write.mjs'
import { capture, sha256 } from './policy.mjs'
import { syntheticFixture } from './synthetic.mjs'
import { transfer } from './update.mjs'

const USB = { usbVendorId: 0x303a, usbProductId: 0x1001 }
const full = 0x1000000
const md5 = bytes => createHash('md5').update(bytes).digest()
const u32 = (data, index = 0) => new DataView(data.buffer, data.byteOffset).getUint32(index * 4, true)

function simulate(t) {
  const port = new EventTarget()
  const rom = {
    port, usb: USB, stubs: 0, closes: 0, requests: 0, id: 0x1840ef,
    security: new Uint8Array(22), registers: { 0x44: 0x22334455, 0x48: 0x0211, 0x54: 8 },
    commands: [], windows: 0,
  }
  rom.security[12] = 9
  port.getInfo = () => rom.usb
  rom.signals = []
  port.setSignals = async state => { rom.signals.push(state) }
  port.open = async options => {
    assert.equal(options.baudRate, 115200)
    rom.opens = (rom.opens || 0) + 1
  }
  port.close = async () => { rom.closes++ }
  Object.defineProperty(globalThis, 'isSecureContext', { configurable: true, value: true })
  Object.defineProperty(navigator, 'serial', { configurable: true, value: {
    async requestPort(options) {
      assert.deepEqual(options, { filters: [USB] })
      rom.requests++
      return port
    },
  }})
  t.after(() => { delete navigator.serial; delete globalThis.isSecureContext })

  const mock = (name, method) => t.mock.method(ESPLoader.prototype, name, method)
  mock('_connectAttempt', async function(mode, reset) {
    if (rom.auto) {
      assert.equal(mode,'usb_reset')
      await reset.reset()
      rom.autoAttempts = (rom.autoAttempts || 0) + 1
      this.syncStubDetected = false
      return rom.unresponsive ? 'no response' : 'success'
    }
    assert.equal(mode, 'no_reset')
    assert.equal(reset, null)
    this.syncStubDetected = !!rom.existing
    return 'success'
  })
  t.mock.method(Transport.prototype, 'readLoop', () => {})
  let burst, pos = 0
  t.mock.method(Transport.prototype, 'read', async () => {
    if (!burst) return new TextEncoder().encode('OHAI')
    if (rom.stall) return new Promise(() => {})
    if (pos === burst.length) return rom.corrupt ? new Uint8Array(16) : md5(burst)
    pos += 4096
    return burst.subarray(pos - 4096, pos)
  })
  t.mock.method(Transport.prototype, 'write', async data => assert.equal(u32(data), pos))
  mock('command', async function(op, data) {
    const ok = new Uint8Array(2)
    switch (op) {
    case this.ESP_GET_SECURITY_INFO: return [0, rom.security]
    case this.ESP_READ_REG:
      if (u32(data) === 0x60002058) return [rom.id, ok]
      return [rom.registers[u32(data) - 0x60007000] ?? 0, ok]
    case this.ESP_WRITE_REG: break // Transient SPI settings during RDID.
    case this.ESP_MEM_BEGIN:
    case this.ESP_MEM_DATA: break
    case this.ESP_MEM_END: rom.stubs++; burst = null; break
    case this.ESP_READ_FLASH:
      rom.windows++
      burst = rom.current.subarray(u32(data), u32(data) + u32(data, 1))
      pos = 0
      break
    case this.ESP_FLASH_BEGIN:
      rom.commands.push(['begin', u32(data), u32(data, 1), u32(data, 2), u32(data, 3)])
      rom.start = u32(data, 3)
      break
    case this.ESP_FLASH_DATA:
      rom.commands.push(['block', u32(data), u32(data, 1)])
      if (rom.fail) throw Error('private driver data')
      rom.current.set(data.subarray(16), rom.start + u32(data, 1) * u32(data))
      break
    case this.ESP_FLASH_END: rom.commands.push(['finish', u32(data)]); break
    case this.ESP_SPI_FLASH_MD5: {
      const sum = md5(rom.current.subarray(u32(data), u32(data) + u32(data, 1)))
      return [0, new Uint8Array([...sum, 0, 0])]
    }
    default: throw Error('Unexpected opcode ' + op)
    }
    return [0, ok]
  })
  return rom
}

test('gesture requests one filtered port, identifies the MAC locally and verifies all 64 read windows', async t => {
  const rom = simulate(t)
  rom.current = (await syntheticFixture()).current
  const request = connect({ writeApp: () => assert.fail() })
  assert.equal(rom.requests, 1)
  const reader = await request
  assert.deepEqual(Object.keys(reader), ['device', 'read', 'close'])
  assert.equal(reader.device, await sha256(new TextEncoder().encode('folio.usb/1\0\x02\x11\x22\x33\x44\x55')))
  let n = 0
  const bytes = await reader.read((now, total) => {
    assert.equal(total, full)
    assert.equal(now, ++n * 0x40000)
  })
  assert.equal(n, 64)
  assert.deepEqual(bytes, rom.current)
  assert.equal(rom.stubs, 1)
  await reader.close()
  await reader.close()
  assert.equal(rom.closes, 1)
  await assert.rejects(reader.read(), /Reconnect/)
  assert.deepEqual(rom.commands, [])
})

test('explicit Connect tries one USB restart on the selected interface, then leaves retry to the owner', async t => {
  const rom = simulate(t)
  rom.auto = true
  rom.usb = { ...USB, usbVendorId:1 }
  await assert.rejects(connect({restart:true}),/serial port/)
  assert.deepEqual(rom.signals,[])
  rom.usb = USB
  rom.unresponsive = true
  await assert.rejects(connect({restart:true}), {name:'ConnectionFailed'})
  assert.equal(rom.autoAttempts,1)
  assert.equal(rom.stubs,0)
  assert(rom.signals.some(s=>s.requestToSend===true))
  assert(rom.signals.some(s=>s.dataTerminalReady===true))
  const count = rom.signals.length
  rom.auto = false
  await (await connect({restart:false})).close()
  assert.equal(rom.signals.length,count)
  rom.auto = true
  rom.unresponsive = false
  await (await connect({restart:true})).close()
  assert.equal(rom.autoAttempts,2)
  assert.equal(rom.stubs,2)
  assert.deepEqual(rom.commands,[])
})

test('refuse wrong port, wrong chip, active stub, failed status or unsupported fuses before uploading RAM stub', async t => {
  const rom = simulate(t)
  rom.usb = { ...USB, usbProductId: 0 }
  await assert.rejects(connect(), /serial port/)
  rom.usb = USB
  rom.existing = true
  await assert.rejects(connect(), /download mode/)
  rom.existing = false
  for (const [index, byte] of [[12, 5], [0, 1], [0, 4], [4, 1], [20, 1]]) {
    rom.security[index] = byte
    await assert.rejects(connect())
    rom.security[index] = index === 12 ? 9 : 0
  }
  for (const [reg, value] of [[0x34, 1 << 18], [0x38, 1 << 20], [0x54, 0], [0x58, 1 << 19]]) {
    const old = rom.registers[reg]
    rom.registers[reg] = value
    await assert.rejects(connect())
    rom.registers[reg] = old
  }
  rom.registers[0x44] = rom.registers[0x48] = 0
  await assert.rejects(connect(), /identity/)
  assert.equal(rom.stubs, 0)
  assert.equal(rom.opens, rom.requests - 1)
  assert.equal(rom.closes, rom.opens)
})

test('require 16 MiB and drop the session on a corrupt transfer', async t => {
  const rom = simulate(t)
  for (const id of [0x1740ef, 0x1840ff, 0x1940ef]) {
    rom.id = id
    await assert.rejects(connect(), /16 MiB/)
  }
  rom.id = 0x1840ef
  rom.current = new Uint8Array(full)
  rom.corrupt = true
  const reader = await connect()
  await assert.rejects(reader.read(), /read failed/)
  assert.equal(rom.windows, 1)
  await assert.rejects(reader.read(), /Reconnect/)
  assert.equal(rom.closes, 4)
})

test('a paused read cannot overlap another or survive disconnect or cancellation', async t => {
  const rom = simulate(t)
  rom.current = new Uint8Array(full)
  rom.stall = true
  let lost = 0
  for (const unplug of [true, false]) {
    const controller = new AbortController()
    const reader = await connect({ signal: controller.signal, onDisconnect: () => lost++ })
    const stuck = reader.read()
    await assert.rejects(reader.read(), /still running/)
    if (unplug) rom.port.dispatchEvent(new Event('disconnect'))
    else controller.abort()
    await assert.rejects(stuck, /closed/)
    await reader.close()
    await assert.rejects(reader.read(), /Reconnect/)
  }
  assert.equal(rom.closes, 2)
  assert.equal(lost, 1)
})

test('a stalled USB driver times out and permanently invalidates the connection', async t => {
  const rom = simulate(t)
  rom.current = new Uint8Array(full)
  rom.stall = true
  const reader = await connect()
  const schedule = setTimeout
  t.mock.method(globalThis, 'setTimeout', (fn, ms) => schedule(fn, ms === 30000 ? 1 : ms))
  await assert.rejects(reader.read(), /closed/)
  await reader.close()
  await assert.rejects(reader.read(), /Reconnect/)
  assert.equal(rom.closes, 1)
})

test('read-only session rejects an unexpected firmware command before reaching the port', async t => {
  const rom = simulate(t)
  const reader = await connect()
  t.mock.method(ESPLoader.prototype, 'readFlash', async function() {
    return this.flashBegin(0x4000, 0x10000)
  })
  await assert.rejects(reader.read(), /only supports backup/)
  assert.deepEqual(rom.commands, [])
})

test('lab adapter refuses manual plans after three successful reads', async t => {
  const rom = simulate(t)
  rom.current = new Uint8Array(full)
  const reader = await qualifiedConnect()
  for (let i = 0; i < 3; i++) await reader.read()
  await assert.rejects(reader.writeApp({ offset: 0, payload: rom.current }), /stopped/)
  assert.deepEqual(rom.commands, [])
})

async function signedTransfer(t) {
  const rom = simulate(t)
  const { current, image, release } = await syntheticFixture()
  rom.current = current.slice()
  const connection = await qualifiedConnect()
  const saved = await capture(connection.device, await connection.read(), await connection.read())
  const files = new Map([['flash.bin', saved.bytes], ['manifest.json', JSON.stringify(saved.manifest)]])
  const folder = {
    async getFileHandle(name, { create } = {}) {
      if (!create && !files.has(name)) throw new DOMException('missing', 'NotFoundError')
      return {
        async getFile() { return new Blob([files.get(name) ?? '']) },
        async createWritable() {
          return { write: bytes => files.set(name, bytes), close: () => {} }
        },
      }
    },
  }
  const { privateKey, publicKey } = await crypto.subtle.generateKey('Ed25519', false, ['sign', 'verify'])
  const manifest = new TextEncoder().encode(JSON.stringify(release))
  const signature = new Uint8Array(await crypto.subtle.sign('Ed25519', privateKey, manifest))
  const source = { image, manifest, signature }
  const run = () => transfer({
    connection, folder, source, pinnedKey: publicKey, consent: 'UPDATE X4 CLASSIC', progress: () => {},
  })
  return { rom, current, image, files, connection, run }
}

test('lab adapter accepts one reviewed transfer, preserves block tail, verifies all bytes and never requests reset', async t => {
  const { rom, current, image, files, connection, run } = await signedTransfer(t)
  const result = await run()
  assert.deepEqual(result, {readback:true, bootConfirmed:false})
  assert.deepEqual(rom.commands, [['begin', 16384, 1, 16384, 65536], ['block', 16384, 0], ['finish', 1]])
  assert.equal(rom.windows, 4 * 64)
  current.set(image, 65536)
  assert.deepEqual(rom.current, current)
  assert(files.has('install.json'))
  await connection.close()
})

test('lab adapter stops on the first failed block, hiding private driver details and preserving the record', async t => {
  const { rom, files, connection, run } = await signedTransfer(t)
  rom.fail = true
  await assert.rejects(run(), { message: 'USB update stopped. Keep the reader connected and follow USB recovery.' })
  assert.deepEqual(rom.commands, [['begin', 16384, 1, 16384, 65536], ['block', 16384, 0]])
  assert(files.has('install.json'))
  await assert.rejects(connection.read(), /Reconnect/)
  await connection.close()
})
