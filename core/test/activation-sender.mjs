// Folio activation v1. R (reader) and B (browser) are 65-byte uncompressed
// P-256 public points. Both peers generate fresh, single-use key pairs.
// context = UTF8("folio.activation/1\n" + origin + "\n") || R || B
// key = HKDF-SHA256(ECDH(R, browserPrivate), salt=SHA256(R), info=context, 32 bytes)
// box = lowerHex(B || random IV[12] || AES-256-GCM(key, IV, UTF8(JSON), AAD=context, tag=16))
// The QR fingerprint is lowerHex(SHA256(R)). The code uses its top 50 bits.
// Compare the first three bytes of SHA256(raw box) on the reader and browser.
const utf8 = new TextEncoder()
const curve = { name: 'ECDH', namedCurve: 'P-256' }
const alphabet = '0123456789ABCDEFGHJKMNPQRSTVWXYZ'
const hex = (bytes) => Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('')
const sha256 = async (bytes) => new Uint8Array(await crypto.subtle.digest('SHA-256', bytes))
const secret = (value) => typeof value === 'string' && /^[a-f0-9]{64}$/.test(value)
const unhex = (value) => Uint8Array.from(value.match(/../g), (pair) => parseInt(pair, 16))

export function codeFromFingerprint(fingerprint) {
  if (!secret(fingerprint)) throw Error('Invalid reader fingerprint.')
  const digest = unhex(fingerprint)
  let result = ''
  for (let bit = 0; bit < 50; bit += 5) {
    const offset = bit >> 3
    const pair = (digest[offset] << 8) | digest[offset + 1]
    result += alphabet[(pair >>> (11 - (bit % 8))) & 31]
  }
  return result
}

async function readerPoint(value) {
  if (typeof value !== 'string' || !/^04[a-f0-9]{128}$/.test(value)) throw Error('Invalid reader key.')
  const bytes = unhex(value)
  // Web Crypto validates the point on import, before any approval is offered.
  const point = await crypto.subtle.importKey('raw', bytes, curve, false, [])
  return { bytes, point }
}

export async function identify(publicKeyHex) {
  const { bytes } = await readerPoint(publicKeyHex)
  const fingerprint = hex(await sha256(bytes))
  return { code: codeFromFingerprint(fingerprint), fingerprint }
}

export async function encryptLink(publicKeyHex, { origin, token, key }) {
  // Export only the existing three reader fields. The browser session, owner
  // credentials, Wi-Fi settings and account details never belong in this box.
  if (
    typeof origin !== 'string' ||
    origin.length > 261 ||
    !/^https:\/\/(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z]{2,63}$/.test(origin) ||
    !secret(token) ||
    !secret(key) ||
    token === key
  )
    throw Error('Invalid library link.')
  const reader = await readerPoint(publicKeyHex)
  const sender = await crypto.subtle.generateKey(curve, false, ['deriveBits'])
  const browser = new Uint8Array(await crypto.subtle.exportKey('raw', sender.publicKey))
  const prefix = utf8.encode('folio.activation/1\n' + origin + '\n')
  const info = new Uint8Array([...prefix, ...reader.bytes, ...browser])
  const salt = await sha256(reader.bytes)
  const shared = new Uint8Array(
    await crypto.subtle.deriveBits({ name: 'ECDH', public: reader.point }, sender.privateKey, 256),
  )
  let material
  try {
    material = await crypto.subtle.importKey('raw', shared, 'HKDF', false, ['deriveKey'])
  } finally {
    shared.fill(0)
  }
  const aes = await crypto.subtle.deriveKey(
    { name: 'HKDF', hash: 'SHA-256', salt, info },
    material,
    { name: 'AES-GCM', length: 256 },
    false,
    ['encrypt'],
  )
  const iv = crypto.getRandomValues(new Uint8Array(12))
  const payload = utf8.encode(JSON.stringify({ origin, token, key }))
  try {
    const ciphertext = await crypto.subtle.encrypt(
      { name: 'AES-GCM', iv, additionalData: info, tagLength: 128 },
      aes,
      payload,
    )
    const raw = new Uint8Array([...browser, ...iv, ...new Uint8Array(ciphertext)])
    return { box: hex(raw), comparison: hex((await sha256(raw)).subarray(0, 3)).toUpperCase() }
  } finally {
    payload.fill(0)
  }
}
