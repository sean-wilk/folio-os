// SPDX-License-Identifier: GPL-3.0-only
import { start } from './ui.mjs'
import { freshFolder, loadBackup } from './files.mjs'
import { connect } from './transport.mjs'

start({
  supported: () => window.isSecureContext && window.top === window &&
    typeof navigator.serial?.requestPort === 'function' && typeof window.showDirectoryPicker === 'function',
  connect,
  choose: async () => freshFolder(await window.showDirectoryPicker({mode:'readwrite'})),
  checkExisting: async () => loadBackup(await window.showDirectoryPicker({mode:'read'}))
})
