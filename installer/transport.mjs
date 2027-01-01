// SPDX-License-Identifier: GPL-3.0-only
// The normal entry point exposes a bounded, read-only session. No serial
// logs, automatic port discovery or reconnect after port loss. Only the
// explicit connect action can request a single USB bootloader reset.
import { ESPLoader, Transport } from '@espressif/esptool-js'
import { sha256 } from './policy.mjs'

const USB = { usbVendorId: 0x303a, usbProductId: 0x1001 }
const FLASH = 16 * 1024 * 1024
// The loader concatenates every frame it receives. Bound copies and verify
// the stub's transfer digest independently for each of these windows.
const WINDOW = 256 * 1024
const EFUSE = 0x60007000
const idle = () => {}
class Stopped extends Error {}
function requireUSB(ok, reason) {
  if (!ok) throw new Stopped(reason)
}

class ChipLoader extends ESPLoader {
  // esptool-js readReg() normally accepts the result without checking the
  // command status. Require both on every register read, including flash ID.
  async readReg(addr, timeout) {
    const data = new Uint8Array(4)
    new DataView(data.buffer).setUint32(0, addr, true)
    const value = await this.checkCommand('read chip settings', this.ESP_READ_REG, data, 0, 0, timeout)
    requireUSB(Number.isInteger(value), 'Could not verify the chip settings.')
    return value >>> 0
  }
}

// Even an accidental call to a flash writer in the read-only build must
// stop before reaching the transport. Only the ID probe configures the
// S3's volatile SPI registers, using a fixed JEDEC read-ID command.
class BackupLoader extends ChipLoader {
  #probing = false
  async runSpiflashCommand(op, data, bits) {
    requireUSB(op === 0x9f && !data.length && bits === 24, 'Unsupported flash command.')
    this.#probing = true
    try { return await super.runSpiflashCommand(op, data, bits) }
    finally { this.#probing = false }
  }
  async command(op, ...args) {
    const allowed = this.IS_STUB
      ? [this.ESP_READ_REG, this.ESP_READ_FLASH]
      : [0x08, this.ESP_GET_SECURITY_INFO, this.ESP_READ_REG, this.ESP_MEM_BEGIN, this.ESP_MEM_DATA, this.ESP_MEM_END]
    if (this.#probing) allowed.push(this.ESP_WRITE_REG)
    requireUSB(allowed.includes(op), 'This connection only supports backup.')
    return super.command(op, ...args)
  }
}

// Compare with folio-install.py chip() and esptool 5.7.0 targets/esp32s3.py.
// Some S3 variants share the low two PSRAM capacity bits.
async function identify(loader) {
  requireUSB(loader.chip?.CHIP_NAME === 'ESP32-S3' && loader.chip.IMAGE_CHIP_ID === 9,
    'Expected an ESP32-S3. Check the reader model.')
  requireUSB(!loader.detectedRunningStub() && !loader.IS_STUB,
    'Enter USB download mode again before connecting.')
  const info = await loader.getSecurityInfo(false)
  requireUSB(loader.secureDownloadMode === false && info.chipId === 9 &&
    Number.isInteger(info.flags) && info.flags >= 0 && info.flags <= 0xffffffff &&
    (info.flags & 0x3f) === 0 && info.flashCryptCnt === 0, 'Unsupported chip or security settings.')
  const word = offset => loader.readReg(EFUSE + offset)
  requireUSB(!(await word(0x34) & (7 << 18)) && !(await word(0x38) & (1 << 20)),
    'Unsupported flash encryption or secure boot settings.')
  const psram = ((await word(0x54) >>> 3) & 3) | (((await word(0x58) >>> 19) & 1) << 2)
  requireUSB(psram === 1, 'Expected 8 MiB of embedded PSRAM.')
  const mac = new Uint8Array(6)
  const view = new DataView(mac.buffer)
  view.setUint32(2, await word(0x44))
  view.setUint16(0, await word(0x48) & 0xffff)
  requireUSB(!mac.every(b => b === 0) && !mac.every(b => b === 255), 'Reader identity unavailable.')
  const tag = new TextEncoder().encode('folio.usb/1\0')
  return sha256(new Uint8Array([...tag, ...mac]))
}

async function checkFlash(loader) {
  await loader.runStub() // Volatile RAM only, after chip checks.
  requireUSB(loader.IS_STUB && loader.FLASH_WRITE_SIZE === 0x4000, 'Unsupported USB transfer mode.')
  const id = await loader.readFlashId()
  const vendor = id & 255
  // Adesto uses the low five bits of byte two instead of byte three.
  requireUSB(Number.isInteger(id) && id >= 0 && id <= 0xffffff && vendor !== 0 && vendor !== 255 &&
    (vendor === 0x1f ? ((id >>> 8) & 31) === 9 : [0x18, 0x38].includes((id >>> 16) & 255)),
    'Expected a 16 MiB flash chip.')
}

// esptool-js can try a second open on chip detection failure. Block that
// fallback. An interrupted session always requires a fresh user selection.
class SinglePort extends Transport {
  trace() {} // Never send traffic or driver messages to the console.
  async connect(...args) {
    requireUSB(!this.started && !this.ended, 'Select the reader again.')
    this.started = true
    await super.connect(...args)
    if (this.ended) {
      await super.disconnect()
      throw new Stopped('Connection closed.')
    }
  }
  async write(packet) {
    requireUSB(!this.ended, 'Connection closed.')
    return super.write(packet)
  }
  async setDTR(state) {
    requireUSB(!this.ended, 'Connection closed.')
    return super.setDTR(state)
  }
  async setRTS(state) {
    requireUSB(!this.ended, 'Connection closed.')
    return super.setRTS(state)
  }
}

// The lab-only adapter is supplied by a separate build entry, never by
// connect options, a query string, a selected file or reader-provided data.
export function connector(extend) {
  return async function connect({ onProgress = idle, onDisconnect = idle, signal, restart = false } = {}) {
    requireUSB(globalThis.isSecureContext && navigator.serial?.requestPort,
      'Use desktop Chrome or Edge on a secure page to connect over USB.')
    signal?.throwIfAborted()
    const port = await navigator.serial.requestPort({ filters: [{ ...USB }] })
    signal?.throwIfAborted()
    const info = port.getInfo()
    requireUSB(info.usbVendorId === USB.usbVendorId && info.usbProductId === USB.usbProductId,
      'Select the Classic USB serial port.')
    const transport = new SinglePort(port)
    const Loader = extend ? ChipLoader : BackupLoader
    const loader = new Loader({
      transport, baudrate: 115200, enableTracing: false, debugLogging: false,
      terminal: { clean: idle, write: idle, writeLine: idle },
    })
    let closing, interrupt, busy = false, extra
    function close() {
      if (!closing) {
        transport.ended = true
        port.removeEventListener('disconnect', lost)
        signal?.removeEventListener('abort', close)
        interrupt?.()
        extra?.clear()
        closing = transport.disconnect().catch(idle)
      }
      return closing
    }
    function lost() {
      if (!closing) {
        close()
        onDisconnect()
      }
    }
    transport.setDeviceLostCallback(lost)
    port.addEventListener('disconnect', lost)
    signal?.addEventListener('abort', close, { once: true })

    // A stalled USB driver can leave a stream promise pending indefinitely.
    // Fail the operation and invalidate the whole session on any I/O error.
    async function run(operation, fallback) {
      requireUSB(!closing && !busy, closing ? 'Reconnect your Classic.' : 'A USB operation is still running.')
      busy = true
      let timer
      const stop = new Promise((_, reject) => {
        interrupt = () => reject(new Stopped('Connection closed. Reconnect your Classic.'))
      })
      function watch() {
        requireUSB(!closing, 'Reconnect your Classic.')
        clearTimeout(timer)
        timer = setTimeout(() => close(), 30000)
      }
      try {
        watch()
        const result = await Promise.race([stop, operation(watch)])
        requireUSB(!closing, 'Reconnect your Classic.')
        return result
      } catch (error) {
        close()
        if (error instanceof Stopped) throw error
        throw new Stopped(fallback)
      } finally {
        clearTimeout(timer)
        interrupt = undefined
        busy = false
      }
    }

    const device = await run(async watch => {
      // The native USB Serial/JTAG interface can request download mode.
      // Never cycle another device or retry reset after a lost connection.
      const auto = !extend && restart === true
      onProgress(auto ? 'Restarting your Classic for the check…' : 'Connecting to your Classic…')
      try {
        await loader.connect(auto ? 'usb_reset' : 'no_reset', auto ? 1 : 2)
      } catch {
        throw Object.assign(new Stopped('Your Classic didn’t respond.'), {name:'ConnectionFailed'})
      }
      watch()
      onProgress('Checking your reader…')
      const device = await identify(loader)
      watch()
      await checkFlash(loader)
      return device
    }, 'Could not verify this reader. Check the model and cable before trying again.')

    function read(progress = idle) {
      return run(async watch => {
        const bytes = new Uint8Array(FLASH)
        for (let offset = 0; offset < FLASH; offset += WINDOW) {
          watch()
          const data = await loader.readFlash(offset, WINDOW)
          requireUSB(data instanceof Uint8Array && data.length === WINDOW, 'Incomplete read. Check the cable and retry.')
          bytes.set(data, offset)
          progress(offset + WINDOW, FLASH)
        }
        await extra?.observe(bytes)
        return bytes
      }, 'USB read failed. Check the cable and enter download mode again.')
    }

    extra = extend?.({ device, run, loader })
    const connection = { device, read, close }
    if (extra) connection.writeApp = extra.writeApp
    return Object.freeze(connection)
  }
}

export const connect = connector()
