// Build a self-contained playtest of the same portable physics as the reader.
// ZIG=/path/to/zig node arcade/build.mjs   (Zig 0.12)
import {execFileSync} from 'node:child_process'
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs'
import {resolve} from 'node:path'
import {createHash} from 'node:crypto'
const zig=process.env.ZIG || 'zig', src=import.meta.dirname, out=resolve(src,'../out/arcade')
mkdirSync(out,{recursive:true})
const run=(...args)=>execFileSync(zig,args,{stdio:'inherit',cwd:out})
run('c++','-target','wasm32-freestanding','-fno-builtin','-nostdlib','-std=c++17','-fno-exceptions','-fno-rtti','-Os','-c',src+'/player.cpp','-o','arcade.o')
run('wasm-ld','--no-entry','--export-memory','--strip-all','arcade.o','-o','arcade.wasm')
const wasm=readFileSync(out+'/arcade.wasm')
if (WebAssembly.Module.imports(new WebAssembly.Module(wasm)).length) throw Error('Unexpected import')
const script=readFileSync(src+'/player.js','utf8').replace('WASM_BYTES',wasm.toString('base64'))
const digest=createHash('sha256').update(script).digest('base64')
// Include the corresponding source for offline copies as well as web previews.
// Store files without compression so rebuilding does not depend on zlib versions.
const sources = execFileSync('python3', ['-I', '-c', `
import sys, zipfile
with zipfile.ZipFile(sys.stdout.buffer,'w') as archive:
    for name in sys.argv[1:]:
        with open(name,'rb') as file:
            archive.writestr(zipfile.ZipInfo(name), file.read())
`, 'LICENSE', 'arcade/README.md', 'arcade/build.mjs', 'arcade/template.html',
    'arcade/player.js', 'arcade/player.cpp', 'arcade/replay.cpp', 'arcade/test.mjs',
    ...['Base','Orbit','Table','Wall',''].map(k=>'core/src/Arcade'+k+'.h'),
    ...['orbit','wall','table'].map(k=>'core/test/arcade-'+k+'.cpp')
], {cwd: resolve(src,'..')})
const html=readFileSync(src+'/template.html','utf8').replace('SOURCE_ZIP',sources.toString('base64')).replace('DIGEST',digest).replace('SCRIPT',()=>script)
writeFileSync(out+'/Folio Arcade.html',html)
console.log('Built offline playtest in '+out)
