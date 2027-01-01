// SPDX-License-Identifier: GPL-3.0-only
import { verifyBackup } from './policy.mjs'

export async function freshFolder(parent) {
  // Never ask to overwrite someone else's directory. Use an unpredictable
  // suffix and check again before creating each file.
  const name = 'Folio-' + new Date().toISOString().slice(0,10) + '-' + crypto.randomUUID().slice(0,12)
  try {
    await parent.getDirectoryHandle(name)
    throw Error('A folder already exists. Choose a different location.')
  } catch (e) {
    if (e.name !== 'NotFoundError') throw e
  }
  return parent.getDirectoryHandle(name, {create:true})
}

async function read(folder, name, size) {
  const file = await (await folder.getFileHandle(name)).getFile()
  if (size ? file.size !== size : !file.size || file.size > 2048) throw Error('Incomplete backup file. Keep the original intact.')
  return new Uint8Array(await file.arrayBuffer())
}

async function put(folder, name, bytes) {
  try {
    await folder.getFileHandle(name)
    throw Error('A backup file already exists. Use a fresh folder.')
  } catch (e) {
    if (e.name !== 'NotFoundError') throw e
  }
  const handle = await folder.getFileHandle(name, {create:true})
  if ((await handle.getFile()).size) throw Error('Refusing to replace a file.')
  const stream = await handle.createWritable()
  try {
    await stream.write(bytes)
    await stream.close()
  } catch (error) {
    await stream.abort().catch(() => {})
    throw error
  }
  const saved = await read(folder, name, bytes.length)
  if (!saved.every((value, i) => bytes[i] === value)) throw Error('The saved file did not verify. Try a new folder.')
}

export async function loadBackup(folder, device) {
  const json = new TextDecoder('utf-8', {fatal:true}).decode(await read(folder, 'manifest.json'))
  const manifest = JSON.parse(json)
  const bytes = await read(folder, 'flash.bin', 0x1000000)
  const info = await verifyBackup(device ?? manifest.device, manifest, bytes)
  return {manifest, bytes, info}
}

const encode = object => new TextEncoder().encode(JSON.stringify(object) + '\n')
export async function saveBackup(folder, capture) {
  await put(folder, 'flash.bin', capture.bytes)
  await put(folder, 'manifest.json', encode(capture.manifest))
  const saved = await loadBackup(folder, capture.manifest.device)
  if (saved.manifest.sha256 !== capture.manifest.sha256) throw Error('The saved copy changed. Use a new folder.')
  return saved.info
}

export async function saveRecord(folder, record) {
  await put(folder, 'install.json', encode(record))
}

export async function loadRecord(folder) {
  return JSON.parse(new TextDecoder('utf-8', { fatal:true }).decode(await read(folder, 'install.json')))
}
