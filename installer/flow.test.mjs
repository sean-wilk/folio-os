// SPDX-License-Identifier: GPL-3.0-only
import test from 'node:test'
import assert from 'node:assert/strict'
import { fakeDirectory, simulatedConnection, simulate, previewRelease } from './simulator.mjs'
import { capture } from './policy.mjs'
import { loadBackup, saveBackup, freshFolder } from './files.mjs'
import { authenticate, transfer } from './update.mjs'

async function fixture() {
  const connection = await simulatedConnection({ delay:0 })
  const folder = fakeDirectory()
  const original = await capture(connection.device, await connection.read(), await connection.read())
  await saveBackup(folder,original)
  return { connection, folder, original, source:connection.source, pinnedKey:connection.pinnedKey,
    consent:'UPDATE X4 CLASSIC', progress:()=>{} }
}

test('only the pinned release, exact signed bytes and matching firmware pass', async () => {
  const {source,pinnedKey} = await fixture()
  assert.equal((await authenticate(pinnedKey,source)).profile,'daily')
  const other = await simulatedConnection()
  await assert.rejects(authenticate(other.pinnedKey,source),/signature/)
  for (const k of ['manifest','signature','image']) {
    const altered = source[k].slice()
    altered[10] ^= 1
    await assert.rejects(authenticate(pinnedKey,{...source,[k]:altered}))
  }
})

test('cancel, stale reader, existing record and read-only connections never start an update', async () => {
  const args = await fixture()
  const {connection,folder} = args
  let attempts = 0
  connection.writeApp = () => { attempts++ }
  await assert.rejects(transfer({...args,consent:''}),/cancelled/)
  await assert.rejects(transfer({...args,connection:{...connection,device:'a'.repeat(64)}}),/verified backup/)
  await assert.rejects(transfer({...args,connection:{...connection,writeApp:undefined}}),/read-only/)
  assert.equal(folder.files.has('install.json'),false)
  folder.files.set('install.json',new Uint8Array([1]))
  await assert.rejects(transfer(args),/already exists/)
  assert.equal(attempts,0)
})

test('save never replaces a previous backup and checking detects corrupted files', async () => {
  const {folder,original} = await fixture()
  await assert.rejects(saveBackup(folder,original),/already exists/)
  await assert.rejects(freshFolder({async getDirectoryHandle(){return folder}}),/already exists/)
  folder.files.get('flash.bin')[0xfffffe] ^= 1
  await assert.rejects(loadBackup(folder),/checksum/)
  folder.files.set('manifest.json',new Uint8Array(2049))
  await assert.rejects(loadBackup(folder),/Incomplete/)
})

test('a verified write never claims a successful boot', async () => {
  const args = await fixture()
  assert.deepEqual(await transfer(args),{readback:true,bootConfirmed:false})
  await assert.rejects(transfer({...args,restore:true}),/cancelled/)
  await transfer({...args,restore:true,consent:'RESTORE X4 CLASSIC'})
  assert.deepEqual(await args.connection.read(),args.original.bytes)
})

test('only the known sample factory image enters first install, and its backup can be restored', async () => {
  const connection = await simulatedConnection({delay:0,fresh:true})
  const original = await capture(connection.device, await connection.read(), await connection.read())
  const folder = fakeDirectory()
  await saveBackup(folder,original)
  assert.equal(original.info.profile,null)
  await assert.rejects(previewRelease(connection,{...original.info,appSha256:'0'.repeat(64)}))
  await assert.rejects(transfer({connection,folder,source:connection.source,pinnedKey:connection.pinnedKey,
    consent:'INSTALL X4 CLASSIC',progress:()=>{}}), /mismatch/)
  assert.equal(folder.files.has('install.json'),false)
  const release = await previewRelease(connection,original.info)
  assert.equal(release.firstInstall,true)
  const task = {connection,folder,release}
  await simulate(task,'update',()=>{})
  await simulate(task,'restore',()=>{})
  assert.deepEqual(await connection.read(),original.bytes)
})
