// Compare the public QR matrix with the actual bits the reader will draw.
import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { fileURLToPath } from 'node:url'
import QRCode from 'qrcode'

const tmp = mkdtempSync(join(tmpdir(), 'folio-qr-'))
try {
  const output = join(tmp, 'public.h')
  execFileSync(process.execPath, [fileURLToPath(new URL('../companion-qr.mjs', import.meta.url)), output])
  const header = readFileSync(output, 'utf8')
  const { modules } = QRCode.create('https://getfolio.org/#android', { errorCorrectionLevel: 'Q' })
  const rows = header.match(/0x[0-9a-f]+/g).map(BigInt)
  assert.equal(rows.length, modules.size)
  assert.equal(Number(header.match(/QrSize=(\d+)/)[1]), modules.size)
  assert.ok((modules.size + 8) * 6 <= 300)
  for (let y = 0; y < modules.size; y++) {
    for (let x = 0; x < modules.size; x++) {
      assert.equal(Number((rows[y] >> BigInt(x)) & 1n), Number(modules.get(y, x)))
    }
  }
} finally {
  rmSync(tmp, { recursive: true, force: true })
}
