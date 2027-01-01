// SPDX-License-Identifier: GPL-3.0-only
import { start } from './ui.mjs'
import { simulatedConnection, fakeDirectory, simulate, previewRelease } from './simulator.mjs'

start({
  connect:options => simulatedConnection({...options,fresh:location.hash !== '#update'}),
  choose:fakeDirectory, demo:simulate, previewRelease,
})
