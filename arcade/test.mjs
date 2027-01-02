// ZIG=... node arcade/test.mjs
import {execFileSync} from 'node:child_process'
import {readFileSync, mkdtempSync, rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import assert from 'node:assert/strict'
const work = mkdtempSync(join(tmpdir(), 'folio-arcade-'))
const cc = process.env.CXX || 'clang++'
const root = join(import.meta.dirname,'..')
function compile(name,source) {
  const output = join(work, name)
  execFileSync(cc,['-std=c++20','-Icore/src','-O1','-Wall','-Wextra','-Werror',
    '-fsanitize=address,undefined','-fno-sanitize-recover=all',source,'-o',output],
    {cwd:root, stdio:'inherit'})
  return output
}
try {
  for(const name of ['orbit','wall','table']) {
    execFileSync(compile(name,'core/test/arcade-'+name+'.cpp'),[],{stdio:'inherit'})
    console.log('Pass · '+name)
  }
  await import('./build.mjs')
  const inputs = [
    '-UUURFLFFLFLFFRFFRFFURRRRFLL--DDFFUDFLDFFRFF',
    '-RUFDDFLLLDLLDDDDRFDDDDDFFURLFFFFRRRDLLFFDDFLLD',
    '-FDDDDDDDDDDDDDLDDDDFRRDDDDFUDDLDDDFFRDDDDFDDL'
  ].map(keys=>keys.replace(/[LRUDF]/g,k=>'LRUDF'.indexOf(k)))
  const native = execFileSync(compile('replay','arcade/replay.cpp'),inputs,{maxBuffer:48<<20})
  const wasm = readFileSync(join(root,'out/arcade/arcade.wasm'))
  const instance = new WebAssembly.Instance(new WebAssembly.Module(wasm),{}).exports
  let offset=0, frames=0
  for(const [game,keys] of inputs.entries()) {
    for(const [index,key] of [...keys].entries()) {
      const start=instance.play(game,key==='-'?-1:Number(key),0)
      const values=[0,1,2,3,4,5].map(i=>instance.metric(i)).join(',')
      const end=native.indexOf(10,offset)
      assert.equal(values,native.toString('ascii',offset,end))
      if(game===0 && index===27) assert.match(values,/^475,3,2,/)
      offset=end+1
      const bytes=432*512
      const actual=Buffer.from(instance.memory.buffer,start,bytes)
      assert.ok(native.subarray(offset,offset+bytes).equals(actual),'different board in game '+game+' at step '+index)
      offset+=bytes
      frames++
    }
  }
  assert.equal(offset,native.length)
  console.log('Pass · native and WebAssembly scores and all pixels match across '+frames+' frames')
} finally {
  rmSync(work,{recursive:true,force:true})
}
