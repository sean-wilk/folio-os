// SPDX-License-Identifier: GPL-3.0-only
// Simulator and tests only. The images contain no machine code and cannot boot.
import { sha256 } from './policy.mjs'

const encode = value => new TextEncoder().encode(value)

// Synthetic framing shared with core/test/usb_installer.py.
export async function syntheticImage(version, profile, size = 256) {
  const app = new Uint8Array(32 + size + 16 + 32)
  const view = new DataView(app.buffer)
  app[0] = 0xe9
  app[1] = 1
  app[12] = 9
  app[23] = 1
  view.setUint32(28, size, true)
  view.setUint32(32, 0xabcd5432, true)
  app.set(encode('FolioCore/' + version + '/x4c/' + profile + '\0'), 64)
  app[app.length - 33] = app.subarray(32, 32 + size).reduce((v, byte) => v ^ byte, 0xef)
  const digest = await crypto.subtle.digest('SHA-256', app.subarray(0, -32))
  app.set(new Uint8Array(digest), app.length - 32)
  return app
}

export async function syntheticFixture() {
  const current = new Uint8Array(0x1000000).fill(0xff)
  current[0] = 0xe9
  current[12] = 9
  current[13] = 0
  const table =
    'aa50010200900000005000006e76730000000000000000000000000000000000' +
    'aa50010000e00000002000006f74616461746100000000000000000000000000' +
    'aa5000100000010000007e006170703000000000000000000000000000000000' +
    'aa50001100007f0000007e006170703100000000000000000000000000000000' +
    'aa5001820000fd00004001007370696666730000000000000000000000000000' +
    'aa5001030040fe0000c00100636f726564756d70000000000000000000000000' +
    'ebebffffffffffffffffffffffffffffcdf6c703ad3f5cfd62194feec63a1c58'
  current.set(Uint8Array.from(table.match(/../g), b => parseInt(b, 16)), 0x8000)
  current.set(encode('XTSF'), 0x7f0000)
  current.set(await syntheticImage('1.5.7-dev', 'daily'), 0x10000)
  current[0x13ff6] = 71 // Detect accidental replacement of the final block tail.
  const image = await syntheticImage('1.6.0', 'daily')
  return {
    device: await sha256(encode('synthetic')),
    current,
    image,
    release: {
      format: 'folio.release/1', board: 'x4c', profile: 'daily', version: '1.6.0',
      bytes: image.length, sha256: await sha256(image),
    },
  }
}
