// MBEDTLS_ROOT=/path/to/built/mbedtls-3.6.6 node core/test/activation-crypto.mjs [path-to-browser-module]
// Uses a stock Unix build (make -C library libmbedcrypto.a) and Node 22 Web Crypto.
import assert from 'node:assert/strict'
import { execFileSync, spawn } from 'node:child_process'
import { once } from 'node:events'
import { mkdtempSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { createInterface } from 'node:readline'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const mbed = process.env.MBEDTLS_ROOT
assert(mbed, 'Set MBEDTLS_ROOT to the built mbedTLS 3.6.6 directory.')
const file = process.argv[2] || join(here, 'activation-sender.mjs')
const { encryptLink, identify } = await import(pathToFileURL(resolve(file)))
const dir = mkdtempSync(join(tmpdir(), 'folio-handoff-'))
const bin = join(dir, 'handoff')
let child
try {
  execFileSync(process.env.CXX || 'c++', [
    '-std=c++20', '-Wall', '-Wextra', '-Werror', '-I' + join(here, '../src'),
    '-I' + join(mbed, 'include'), join(here, 'activation-crypto.cpp'),
    join(mbed, 'library/libmbedcrypto.a'), '-o', bin,
  ], { stdio: 'inherit' })
  child = spawn(bin, { stdio: ['pipe', 'pipe', 'inherit'] })
  const closed = once(child, 'close')
  let count = 0
  let previous
  for await (const line of createInterface({ input: child.stdout })) {
    const [mode, publicKey, code, fingerprint] = line.split(' ')
    assert.deepEqual(await identify(publicKey), { code, fingerprint })
    const { box, comparison } = await encryptLink(publicKey, {
      origin: 'https://library.example.test', token: 'a'.repeat(64), key: 'b'.repeat(64),
    })
    const bad = {
      'changed-tag': box.slice(0, -1) + (box.endsWith('0') ? '1' : '0'),
      'wrong-reader': previous,
      truncated: box.slice(0, 40),
      'bad-hex': box.slice(0, -1) + '!',
      'bad-point': '04' + '00'.repeat(64) + box.slice(130),
      oversize: box.padEnd(1212, '0'),
    }
    child.stdin.write((bad[mode] || box) + ' ' + comparison + '\n')
    previous = box
    count++
  }
  assert.deepEqual(await closed, [0, null])
  assert.equal(count, 10)
  console.log('PASS · browser to Classic mbedTLS · matching QR, code, envelope, decline on invalid data and cleanup')
} finally {
  child?.kill()
  rmSync(dir, { recursive: true, force: true })
}
