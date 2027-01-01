// SPDX-License-Identifier: GPL-3.0-only
// Use synthetic readers and intercept browser hardware APIs before page scripts run.
import assert from 'node:assert/strict'
import { once } from 'node:events'
import { chromium, webkit } from 'playwright'
import { build } from 'esbuild'
import { preview } from './preview.mjs'

// Use the actual USB page with a transport double and an isolated browser
// filesystem. This entry is never written to disk or served by preview.mjs.
const fixture = await build({
  entryPoints:['live.mjs'],bundle:true,write:false,format:'esm',
  plugins:[{name:'test-port',setup(ctx){
    ctx.onLoad({filter:/[/\\]transport\.mjs$/},()=>({
      resolveDir:process.cwd(),
      contents:`
        import {syntheticFixture} from './synthetic.mjs'
        export async function connect({onDisconnect,restart}) {
          window.restarts ??= []
          window.restarts.push(restart)
          if (window.restarts.length===1) throw Object.assign(Error('No response'),{name:'ConnectionFailed'})
          const {device,current} = await syntheticFixture()
          window.pullCable = onDisconnect
          return {device, async read(){ return current.slice() }, async close(){window.closedUSB=true}}
        }
      `
    }))
  }}]
})
const host = preview().listen(0,'127.0.0.1')
await once(host,'listening')
const origin = 'http://127.0.0.1:'+host.address().port
try {
  for (const [engine,width] of [[chromium,1280],[webkit,375]]) {
    const browser=await engine.launch()
    try {
      const p=await browser.newPage({viewport:{width,height:850}})
      p.setDefaultTimeout(5500)
      const errors=[]
      p.on('pageerror',e=>errors.push(e.message))
      p.on('request',r=>{ if(new URL(r.url()).origin!==origin) errors.push('External connection') })
      await p.addInitScript(()=>{
        window.prompts=0
        Object.defineProperty(navigator,'serial',{value:{async requestPort({filters}){
          if(filters[0].usbVendorId!==0x303a || filters[0].usbProductId!==0x1001) throw Error('Wrong port')
          window.prompts++
          throw new DOMException('Cancelled','NotFoundError')
        }}})
        window.showDirectoryPicker=async()=>{window.prompts++;throw new DOMException('Cancelled','AbortError')}
      })
      const button=name=>p.getByRole('button',{name,exact:true})
      const title=async name=>p.locator('#heading').getByText(name,{exact:true}).or(p.getByRole('heading',{name,exact:true})).first().waitFor()
      const shot=async step=>{
        assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth))
        if (process.env.FOLIO_SHOTS) await p.screenshot({path:process.env.FOLIO_SHOTS+'/'+step+'-'+width+'.png'})
      }
      await p.goto(origin)
      await title('Plug in your reader')
      await shot('usb')
      const choose = button('Connect my X4 Classic')
      assert.equal(await p.evaluate(()=>window.prompts),0)
      await choose.click()
      await p.getByText(/No reader selected/).waitFor()
      assert.equal(await p.evaluate(()=>window.prompts),1)
      await p.locator('#files-help summary').click()
      await button('Check a saved backup').click()
      await title('Plug in your reader')
      await p.click('#mode')
      await title('Meet your demo reader')
      const prepare=async (fresh=false)=>{
        await button('Connect demo reader').click()
        await title(fresh ? 'Ready to install Folio' : 'An update is ready')
        assert.equal(await p.locator('.work select,.work input').count(),0)
        assert.doesNotMatch(await p.locator('.work').innerText(),/slot|app0|app1|bootloader|flash|partition/i)
      }
      await prepare(true)
      await shot('install')
      await button('Later').click()
      await prepare(true)
      await button('Install Folio').click()
      await title('Installation verified')
      await button('Try an update').click()
      await prepare()
      await shot('review')
      await button('Update Folio').click()
      await title('Update verified')
      await shot('success')
      await button('Restart demo').click()
      await prepare()
      await p.locator('#more summary').click()
      await button('Simulate interruption').click()
      await title('Installation interrupted')
      await button('Restore backup').click()
      await title('Recovery verified')
      assert.equal(await p.evaluate(()=>window.prompts),0)
      await p.route(origin+'/live.js', route=>route.fulfill({
        contentType:'text/javascript',body:fixture.outputFiles[0].text
      }))
      await p.goto(origin)
      await choose.click()
      await title('Let’s try the buttons')
      await choose.click()
      await title('Save a backup')
      assert.deepEqual(await p.evaluate(()=>window.restarts),[true,false])
      await button('Save backup').click()
      await title('Save a backup')
      await p.evaluate(()=>window.pullCable())
      await title('Check stopped')
      assert(await p.evaluate(()=>window.closedUSB))
      await button('Start again').click()
      if (engine===chromium) {
        await p.evaluate(async()=>{
          const root=await navigator.storage.getDirectory()
          window.showDirectoryPicker=async({mode})=>{
            if (mode==='readwrite') return root
            for await (const entry of root.values()) return entry
          }
        })
        await choose.click()
        await button('Save backup').click()
        await title('Backup verified')
        assert.deepEqual(await p.locator('#actions button').allTextContents(),['Done'])
        await button('Done').click()
        await p.locator('#files-help summary').click()
        await button('Check a saved backup').click()
        await title('Backup verified')
        await p.getByText(/cannot confirm which reader/).waitFor()
      }
      await p.addInitScript(()=>{Object.defineProperty(window,'showDirectoryPicker',{value:undefined})})
      await p.goto(origin)
      await title('Use a desktop browser')
      assert.equal(await p.evaluate(()=>window.prompts),0)
      assert.deepEqual(errors,[])
      console.log(engine.name(),width,'PASS port guard, cancellation, disconnect, fallback, signed demo and recovery')
    } finally { await browser.close() }
  }
} finally { host.closeAllConnections();host.close() }
