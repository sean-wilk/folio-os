// SPDX-License-Identifier: GPL-3.0-only
import { landscape } from './device-art.mjs'
import { capture, inspect } from './policy.mjs'
import { saveBackup } from './files.mjs'

const $ = id => document.getElementById(id)
const make = (tag, text) => {
  const e = document.createElement(tag)
  if (text) e.textContent = text
  return e
}
function show(title, step, demo, focus = true) {
  document.body.classList.toggle('in-progress',step>0)
  const names = demo ? ['Connect','Review','Install'] : ['Connect','Check','Back up']
  $('steps').replaceChildren(...names.map((name, i) => {
    const li = make('li',name)
    li.prepend(make('span', i < step ? '✓' : String(i+1)))
    if (i < step) li.className = 'done'
    if (i === step) li.setAttribute('aria-current','step')
    return li
  }))
  $('content').replaceChildren()
  $('actions').replaceChildren()
  $('more').replaceChildren()
  $('progress').hidden = true
  $('heading').textContent = title
  $('feedback').textContent = ''
  $('feedback').className = ''
  if (focus) $('heading').focus({preventScroll:true})
}
function line(text, kind = '') {
  const p = make('p', text)
  p.className = kind
  $('content').append(p)
}
function rows(values) {
  const list = make('dl')
  for (const [key, value] of values) list.append(make('dt',key),make('dd',value))
  $('content').append(list)
}
function button(text, action, primary = false) {
  const btn = make('button',text)
  btn.type = 'button'
  if (primary) btn.className = 'primary'
  $('actions').append(btn)
  btn.onclick = action
  return btn
}
function info(summary) {
  const edition = {daily:'Daily', paper:'Paper'}[summary.profile]
  $('caption').textContent = edition ? 'FOLIO ' + edition.toUpperCase() : 'X4 CLASSIC'
  rows([['Reader','X4 Classic'],['Installed', edition ? 'Folio ' + edition : 'Not recognised'],
    ['Version',summary.version || 'Unknown']])
}
function message(text, error = false) {
  $('feedback').className = error ? 'error' : ''
  $('feedback').textContent = text
}
function meter(stage, ratio) {
  const value = Math.min(100,Math.floor(100 * ratio))
  $('progress').hidden = false
  $('progress').value = value
  message(stage + ' · ' + value + '%')
}

export function start({connect, choose, demo, supported, checkExisting, previewRelease}) {
  landscape($('art'))
  if (demo) {
    $('intro').textContent = 'Folio for your Classic.'
    $('lead').textContent = 'Interactive demo · No reader or cable needed.'
    $('mode').textContent = 'Exit demo'
    $('mode').href = './index.html'
    $('privacy').textContent = 'Demo only. All changes disappear when you close this tab.'
    document.title = 'Installer demo · Folio'
  }
  $('files-help').hidden = demo || !supported()
  if (!$('files-help').hidden) {
    const verify = make('button','Check a saved backup')
    verify.onclick = compare
    $('files-help').append(verify)
  }
  let session, busy = false
  const active = task => session === task && !task.abort.signal.aborted
  function drop() {
    const task = session
    session = null
    busy = false
    if (task) {
      task.abort.abort()
      task.connection?.close().catch(() => {})
      task.first = null
      task.folder = null
    }
  }
  window.addEventListener('pagehide', drop)
  window.addEventListener('pageshow', event => { if (event.persisted) home() })
  window.addEventListener('beforeunload', event => {
    if (busy && !demo) { event.preventDefault(); event.returnValue = true }
  })
  const stop = () => {
    drop()
    home()
    message(demo ? 'Demo reset.' : 'USB session ended. Tap Reset once to start your Classic normally.')
  }
  function fail(task, error) {
    if (!active(task)) return
    const wasConnected = task.usb
    drop()
    if (wasConnected && error.name === 'ConnectionFailed') return help(true)
    show('Check stopped', 0, demo)
    const reason = error instanceof DOMException || error instanceof TypeError || error instanceof SyntaxError
      ? 'The browser could not complete this step. Check USB and folder permissions.'
      : error.message
    line(wasConnected ? 'We couldn’t finish checking this reader.' : reason || 'The reader could not be verified.')
    if (wasConnected) {
      const technical = make('details')
      technical.append(make('summary','What happened?'), make('p',reason))
      $('content').append(technical)
    }
    line(demo ? 'Reset the demo to try again.' : 'No firmware was written.' +
      (wasConnected ? ' Tap Reset once to return to Folio. Keep any partial backup separate.' : ''), 'note')
    button('Start again', () => home(), true)
  }
  function home(first = false) {
    $('caption').textContent = demo ? 'DEMO READER' : 'X4 CLASSIC'
    show(demo ? 'Meet your demo reader' : 'Plug in your reader', 0, demo, !first)
    $('files-help').open = false
    if (demo) {
      line('Folio checks your reader and finds the right version for you.')
      line('This is a simulation. Nothing on your own reader or computer will change.', 'note')
      button('Connect demo reader', () => begin(), true)
      return
    }
    if (!supported()) {
      show('Use a desktop browser',0,false,!first)
      line('Open this page in desktop Chrome or Edge over HTTPS. Your browser needs USB serial access and a local folder picker.')
      line('Android can already update the companion app. Reader firmware still needs a computer and a USB data cable.','note')
      button('Try a demo', () => location.assign('./demo.html'), true)
      return
    }
    line('Back up your card and remove it with the reader off. Plug your charged Classic into this computer with a USB data cable.')
    line('Choose your reader when the browser asks. Folio will try to restart it for the check.','note')
    line('For the X4 Classic without a touchscreen. This preview won’t install anything.')
    button('Connect my X4 Classic', () => begin(),true)
    button('Can’t connect?', () => help())
  }
  function help(failed = false) {
    show(failed ? 'Let’s try the buttons' : 'Can’t see your Classic?',0,false)
    line('Check the cable at both ends and close any other app using your reader. Leave just your X4 Classic plugged in.')
    const steps = make('ol')
    for (const t of ['Hold the upper page button on the right.',
      'Tap Reset once, then let go of the page button.',
      'Choose your Classic in the browser. It may be called USB JTAG/serial.']) steps.append(make('li',t))
    $('content').append(steps)
    line('The screen may stay the same. If you’re unsure which device to choose, stop here.', 'note')
    button('Connect my X4 Classic',()=>begin(true),true)
    button('Back',()=>home())
  }
  async function compare() {
    if (session) return
    const task = session = {abort:new AbortController()}
    try {
      const pending = checkExisting()
      $('files-help').open = false
      show('Check a saved backup',1,false)
      line('Choose the folder containing flash.bin and manifest.json. This checks the files locally without connecting a reader.')
      const saved = await pending
      if (!active(task)) return
      drop()
      show('Backup verified',3,false)
      info(saved.info)
      line('The files agree and the application passes inspection. This check cannot confirm which reader the backup belongs to.')
      button('Done', () => home(),true)
    } catch (e) {
      if (active(task) && e.name === 'AbortError') { drop(); home() }
      else fail(task,e)
    }
  }
  async function begin(manual = false) {
    if (session) return
    const task = session = {abort:new AbortController(),usb:!demo}
    try {
      const opening = connect({
        restart:!demo && !manual,
        signal:task.abort.signal,
        onProgress: text => { if (active(task)) message(text) },
        onDisconnect: () => fail(task, Error('USB connection lost. Check the cable and re-enter download mode.'))
      })
      busy = true
      show('Checking your Classic',demo ? 0 : 1, demo)
      line(demo ? 'Finding the right version for this reader.' :
        'Choose your Classic when asked. Keep it plugged in while we check it.')
      button('Cancel',stop)
      const connection = await opening
      if (!active(task)) { await connection.close(); return }
      task.connection = connection
      const first = await connection.read((n,total) => { if(active(task)) meter('Checking your reader',n/total) })
      if (!active(task)) return
      task.first = first
      task.info = await inspect(first)
      if (demo && active(task)) {
        task.release = await previewRelease(connection,task.info)
        if (active(task)) review(task)
      } else if (active(task)) backup(task)
    } catch (e) {
      if (active(task) && e.name === 'NotFoundError') { drop(); home(); message('No reader selected. If the list is empty, choose “Can’t connect?”') }
      else fail(task,e)
    }
  }
  function backup(task) {
    busy = false
    show('Save a backup',2,false)
    info(task.info)
    line('Choose a private folder on this computer. We’ll save and verify a copy of your reader software and settings.')
    line('Keep it off shared drives and cloud storage. The files can contain Wi-Fi and pairing details.', 'note')
    button('Save backup', () => save(task), true)
    button('Disconnect',stop)
  }
  async function save(task,action) {
    if (!active(task) || busy) return
    busy = true
    try {
      const pending = choose()
      show('Backing up your Classic',2,demo)
      line('Keep this window open. We’ll check the backup before continuing.')
      task.folder = await pending
      if (!active(task)) return
      const second = await task.connection.read((n,total)=>{if(active(task))meter('Making a backup',n/total)})
      if (!active(task)) return
      const copy = await capture(task.connection.device,task.first,second)
      task.first = null
      if (!active(task)) return
      message('Checking saved files…')
      const summary = await saveBackup(task.folder,copy)
      if (!active(task)) return
      busy = false
      if (demo) return run(task,action)
      const name = task.folder.name
      await task.connection.close()
      if (!active(task)) return
      drop()
      show('Backup verified',3,false)
      info(summary)
      line('Keep the folder “' + name + '” and both files together. No firmware was changed.')
      line('Tap Reset once to start your Classic. Switch it off before putting your card back in.', 'note')
      button('Done', () => home(),true)
    } catch (e) {
      if (!demo && active(task) && e.name === 'AbortError' && !task.folder) backup(task)
      else fail(task,e)
    }
  }

  // Only the separate demo entry has an update implementation.
  function review(task) {
    busy = false
    const fresh = task.release.firstInstall
    show(fresh ? 'Ready to install Folio' : 'An update is ready',1,true)
    $('caption').textContent = 'X4 CLASSIC'
    rows([['Reader','X4 Classic'],['Current', fresh ? 'Original software' : 'Folio '+task.info.version],
      ['New version','Folio '+task.release.version]])
    line('Read EPUBs, save articles and pick up where you left off across devices.')
    line('We’ll back up your reader first. Keep it plugged in until the check finishes.', 'note')
    button(fresh ? 'Install Folio' : 'Update Folio', () => save(task,'update'), true)
    button('Later', stop)
    const more = make('details')
    const interrupt = make('button','Simulate interruption')
    interrupt.onclick = () => save(task,'interrupt')
    more.append(make('summary','What if the cable comes loose?'), interrupt)
    $('more').append(more)
  }
  async function run(task, action) {
    if (!demo || !active(task) || busy) return
    busy = true
    const restore = action === 'restore'
    show(restore ? 'Restoring your backup' : 'Installing Folio',2,true)
    line('Keep the reader plugged in and this window open.')
    try {
      await demo(task,action,(stage,ratio)=>{if(active(task))meter(stage,ratio)})
      if (!active(task)) return
      const version = restore ? task.info.version : task.release.version
      drop()
      show(restore ? 'Recovery verified' : task.release.firstInstall ? 'Installation verified' : 'Update verified',3,true)
      rows([['Reader','X4 Classic'],['Software',version ? 'Folio '+version : 'Original software']])
      line('On a real reader, tap Reset once and check About to confirm it started. This demo ends after checking the installed software.')
      if (task.release.firstInstall) button('Try an update',()=>{ location.hash = 'update'; home() },true)
      else button('Restart demo',()=>home(),true)
    } catch (e) {
      if (active(task) && e.name === 'SimulatedInterruption') {
        busy = false
        show('Installation interrupted',2,true)
        line('Your backup is ready. You can put the previous software back on this demo reader.')
        line('For a real interruption, keep the backup folder and follow the USB recovery guide.','note')
        button('Restore backup', () => run(task,'restore'),true)
        button('Cancel',stop)
      } else fail(task,e)
    }
  }
  home(true)
}
