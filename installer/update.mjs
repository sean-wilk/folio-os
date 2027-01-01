// SPDX-License-Identifier: GPL-3.0-only
// For the simulator and future qualification harness only. No production
// signing key, release selection or physical writer is supplied by this module.
import { sha256, planUpdate, planRestore, verifyReadback } from './policy.mjs'
import { loadBackup, saveRecord, loadRecord } from './files.mjs'

const approved = new WeakSet()
export function consumeAuthorisedPlan(plan) {
  return approved.delete(plan)
}

export async function authenticate(pinnedKey, {manifest, signature, image}) {
  if (pinnedKey?.algorithm?.name !== 'Ed25519' || pinnedKey.type !== 'public' ||
      !(manifest instanceof Uint8Array) || manifest.length > 1024 ||
      !(signature instanceof Uint8Array) || signature.length !== 64 ||
      !(image instanceof Uint8Array) || !image.length || image.length > 0x7e0000)
    throw Error('A signed Folio release is required.')
  const signed = manifest.slice()
  if (!(await crypto.subtle.verify('Ed25519', pinnedKey, signature, signed))) throw Error('Untrusted firmware signature.')
  const text = new TextDecoder('utf-8', {fatal:true,ignoreBOM:true}).decode(signed)
  const {profile, version} = JSON.parse(text)
  if (!['daily','paper'].includes(profile) || typeof version !== 'string' ||
      !/^(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})$/.test(version))
    throw Error('This is not a stable reader release.')
  const release = {format:'folio.release/1', board:'x4c', profile, version, bytes:image.length, sha256:await sha256(image)}
  if (JSON.stringify(release) !== text) throw Error('The signed release does not match the firmware.')
  return release
}

// Repeat all checks on the actual bytes after the owner has reviewed the
// edition and version. No implicit retry, reconnect or fallback write.
export async function transfer({connection, folder, source, pinnedKey, consent, progress, restore = false, factoryHash}) {
  if (typeof connection.writeApp !== 'function') throw Error('This connection is read-only.')
  const device = connection.device
  const {manifest, bytes:backup, info} = await loadBackup(folder, device)
  const report = stage => (now, size) => progress(stage, now / size)
  let plan
  if (restore) {
    const record = await loadRecord(folder)
    if (consent !== 'RESTORE X4 CLASSIC') throw Error('Recovery cancelled.')
    const current = await connection.read(report('Rechecking reader'))
    plan = await planRestore({device, manifest, backup, current, record})
  } else {
    const release = await authenticate(pinnedKey, source)
    const fresh = !info.profile && info.appSha256 === factoryHash
    if (fresh ? consent !== 'INSTALL X4 CLASSIC' :
      consent !== 'UPDATE X4 CLASSIC' || info.profile !== release.profile) throw Error('Update cancelled or edition mismatch.')
    const current = await connection.read(report('Rechecking reader'))
    plan = await planUpdate({device, manifest, backup, current, image:source.image, release, factoryHash})
    await saveRecord(folder, plan.record)
  }
  if (device !== connection.device) throw Error('The reader changed. Stop here.')
  approved.add(plan)
  try {
    await connection.writeApp(plan, report(restore ? 'Restoring' : 'Installing Folio'))
  } finally {
    approved.delete(plan)
  }
  const actual = await connection.read(report('Checking installed software'))
  await verifyReadback(plan.expected, actual)
  return {readback:true, bootConfirmed:false}
}
