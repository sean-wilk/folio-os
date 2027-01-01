// SPDX-License-Identifier: GPL-3.0-only
import { build } from 'esbuild'
import { readFile, writeFile, mkdir, copyFile } from 'node:fs/promises'
import { fileURLToPath } from 'node:url'
import { join } from 'node:path'

const root = fileURLToPath(new URL('.',import.meta.url))
const out = join(root,'../out/installer')
await mkdir(out, {recursive:true})
const read = path => readFile(join(root,path),'utf8')
const shell = await read('index.html')
for (const entry of ['live','demo']) {
  const built = await build({
    absWorkingDir:root, entryPoints:[entry+'.mjs'], bundle:true, minify:true,
    treeShaking:true, platform:'browser', format:'esm', target:'es2022',
    write:false, metafile:true, legalComments:'inline',
  })
  const inputs = Object.keys(built.metafile.inputs)
  const exclude = entry === 'live' ? ['simulator.mjs','demo.mjs','synthetic.mjs','update.mjs']
    : ['live.mjs','transport.mjs']
  if (inputs.some(f => [...exclude,'write.mjs'].includes(f) ||
        (entry==='demo' && f.startsWith('node_modules/'))) || built.outputFiles.length !== 1)
    throw Error('Check the boundary between the USB and simulator bundles.')
  await writeFile(join(out,entry+'.js'),built.outputFiles[0].contents)
  await writeFile(join(out,entry==='live'?'index.html':'demo.html'),shell.replace('ENTRY.js',entry+'.js'))
}
await copyFile(join(root,'style.css'),join(out,'style.css'))
const notices = ['Folio OS · GPL-3.0-only\nhttps://github.com/sean-wilk/folio-os',await read('../LICENSE')]
for (const [pkg,license] of [['@espressif/esptool-js','LICENSE'],['atob-lite','LICENSE.md'],['esp-flasher-stub','LICENSE-APACHE'],['pako','LICENSE']]) {
  const dir='node_modules/'+pkg+'/'
  notices.push(pkg+' '+JSON.parse(await read(dir+'package.json')).version,await read(dir+license))
}
const zlib = (await read('node_modules/pako/lib/zlib/inflate.js')).split('\n').filter(line=>line.startsWith('//'))
const end = zlib.findIndex(line=>line.includes('any source distribution.'))
if (end < 0) throw Error('Check the pako zlib notice.')
notices.push(zlib.slice(0,end+1).join('\n'))
await writeFile(join(out,'NOTICES.txt'),notices.join('\n\n'))
console.log('Built the read-only installer and isolated demo in out/installer.')
