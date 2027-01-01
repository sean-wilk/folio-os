// SPDX-License-Identifier: GPL-3.0-only
// This bundle has no serial adapter, real firmware, local file picker or
// provisioned signing material. All bytes and keys are disposable.
import { syntheticFixture, syntheticImage } from './synthetic.mjs'
import { authenticate, transfer, consumeAuthorisedPlan } from './update.mjs'

// Only the non-bootable synthetic fixture has this digest.
const sampleFactory = 'de7ec4e9db7ecc16f39941a0fe62d264222ec9654c5414a78910811706b22c97'
export async function previewRelease(connection,info) {
  const release = await authenticate(connection.pinnedKey, connection.source)
  if (info.profile === release.profile) return {version:release.version, firstInstall:false}
  if (!info.profile && info.appSha256 === sampleFactory) return {version:release.version, firstInstall:true}
  throw Error('No compatible release for this reader.')
}

export function fakeDirectory() {
  const files = new Map()
  return {
    name:'Demo',
    files,
    async getFileHandle(name, options) {
      if (!files.has(name)) {
        if (!options?.create) throw new DOMException('No such file', 'NotFoundError')
        files.set(name,new Uint8Array())
      }
      return {
        async getFile() { return new Blob([files.get(name)]) },
        async createWritable() {
          let contents
          return {
            async write(bytes) { contents = bytes.slice() },
            async close() { files.set(name,contents) },
            async abort() {}
          }
        }
      }
    }
  }
}

export async function simulatedConnection({signal, delay = 10, fresh = false} = {}) {
  const {device, current, release, image} = await syntheticFixture()
  if (fresh) current.set(await syntheticImage('sample','factory'),0x10000)
  const {publicKey, privateKey} = await crypto.subtle.generateKey('Ed25519', false, ['sign','verify'])
  const manifest = new TextEncoder().encode(JSON.stringify(release))
  const signature = new Uint8Array(await crypto.subtle.sign('Ed25519', privateKey, manifest))
  let closed = false
  async function tick(progress) {
    for (let n=1;n<=16;n++) {
      if (delay) await new Promise(resolve => setTimeout(resolve,delay))
      signal?.throwIfAborted()
      if (closed) throw Error('Demo reader disconnected.')
      progress?.(n,16)
    }
  }
  return {
    device, version:release.version, source:{manifest,signature,image}, pinnedKey:publicKey,
    async read(progress) { await tick(progress); return current.slice() },
    async close() { closed = true },
    async writeApp(plan,progress) {
      if (!consumeAuthorisedPlan(plan)) throw Error('Missing plan approval.')
      await tick(progress)
      if (this.interrupt) {
        // Lose the rest of the first block after the erase and a partial write.
        this.interrupt = false
        current.fill(255,plan.offset,plan.offset+plan.payload.length)
        current.set(plan.payload.subarray(0,128),plan.offset)
        throw Object.assign(Error('Interrupted'), {name:'SimulatedInterruption'})
      }
      current.set(plan.payload, plan.offset)
    }
  }
}

export function simulate({connection,folder,release}, action, progress) {
  const restore = action === 'restore'
  connection.interrupt = action === 'interrupt'
  return transfer({
    connection, folder, restore, progress, source:connection.source, pinnedKey:connection.pinnedKey,
    factoryHash:sampleFactory,
    consent: restore ? 'RESTORE X4 CLASSIC' : release.firstInstall ? 'INSTALL X4 CLASSIC' : 'UPDATE X4 CLASSIC'
  })
}
