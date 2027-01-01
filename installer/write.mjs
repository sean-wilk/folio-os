// SPDX-License-Identifier: GPL-3.0-only
// Qualification harness ONLY. Never import this adapter in the public site.
// An interrupted installation needs the independent USB recovery procedure.
// The public adapter is read-only, even when a release file is supplied.
import { connector } from './transport.mjs'
import { consumeAuthorisedPlan } from './update.mjs'
import { inspect, sha256, verifyReadback } from './policy.mjs'

const START = 0x10000, LIMIT = 0x7f0000, BLOCK = 0x4000
const guard = ok => { if (!ok) throw Error('Unsafe USB operation.') }

export const qualifiedConnect = connector(({ device, run, loader }) => {
  let original, digest, reads = 0, used = false

  function clear() {
    used = true
    original = undefined
  }

  async function observe(bytes) {
    if (used) return // The caller verifies a full readback after the write.
    const next = await sha256(bytes)
    if (used) return
    if (reads) guard(digest === next)
    else {
      original = new Uint8Array(bytes)
      digest = next
    }
    reads++
  }

  function writeApp(plan, progress) {
    return run(async watch => {
      // Two backup passes and a fresh read after user approval. No direct,
      // replayed or recovery plans. Only one attempt per physical session.
      guard(!used && reads >= 3 && plan.firstInstall === false && consumeAuthorisedPlan(plan))
      const before = original
      clear()
      const { offset, payload, expected, record } = plan
      guard(record?.device === device && record.backup === digest && offset === START &&
        payload instanceof Uint8Array && payload.length === record.bytes &&
        payload.length > 0 && payload.length % BLOCK === 0 && START + payload.length <= LIMIT &&
        expected instanceof Uint8Array && expected.length === before.length)
      const installed = record.installed
      const data = new Uint8Array(payload)
      const after = new Uint8Array(expected)
      guard(await sha256(data) === installed)
      const { appBytes, version, profile } = await inspect(after)
      guard(version && profile && Math.ceil(appBytes / BLOCK) * BLOCK === data.length)
      // The stub erases entire blocks. The final one must retain all bytes
      // following the exact application, including old non-FF tail bytes.
      before.set(data.subarray(0, appBytes), START)
      await verifyReadback(before, after)
      guard(data.every((byte, i) => after[START + i] === byte))
      guard(loader.IS_STUB && loader.FLASH_WRITE_SIZE === BLOCK && loader.canVerifyWrittenFlashMd5())
      watch()
      loader.WRITE_BLOCK_ATTEMPTS = 1
      // esptool-js 0.8.3 uses flashFinish(false) and verifies the stub digest.
      // Its uncompressed path pads short blocks, hence the alignment above.
      await loader.writeFlash({
        fileArray: [{ address: START, data }],
        flashMode: 'keep', flashSize: 'keep', flashFreq: 'keep',
        eraseAll: false, compress: false,
        reportProgress: (_, now, size) => {
          watch()
          progress?.(now, size)
        },
      })
    }, 'USB update stopped. Keep the reader connected and follow USB recovery.')
  }

  return { clear, observe, writeApp }
})
