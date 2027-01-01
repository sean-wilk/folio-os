import QRCode from 'qrcode'
import { writeFileSync } from 'node:fs'

// This is deliberately public. Never put the Bluetooth code or a reader key here.
const address = 'https://folio-relay-production-a67bb8aa.up.railway.app/'
const { modules } = QRCode.create(address, { errorCorrectionLevel: 'Q' })
const rows = []
for (let y = 0; y < modules.size; y++) {
  let row = 0n
  for (let x = 0; x < modules.size; x++) if (modules.get(y, x)) row |= 1n << BigInt(x)
  rows.push('0x' + row.toString(16) + 'ULL')
}
if ((modules.size + 8) * 6 > 300) throw Error('QR exceeds the reserved area')
writeFileSync(
  process.argv[2],
  '#pragma once\nnamespace core {\ninline constexpr int QrSize=' +
    modules.size +
    ';\ninline constexpr uint64_t QrRows[]={' +
    rows.join(',') +
    '};\n}\n',
)
