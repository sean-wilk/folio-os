'use strict'

const one = id => document.getElementById(id)
const hosted = location.pathname === '/arcade.html' && /^https?:$/.test(location.protocol)
if (hosted) for (const name of ['back', 'offline', 'offline-mobile', 'return-mobile']) one(name).hidden = false
const tabs = [...document.querySelectorAll('nav button')]
const keys = [...document.querySelectorAll('[data-key]')]
const board = document.querySelector('canvas')
const ctx = board.getContext('2d', {alpha:false})
const frame = ctx.createImageData(432,512)
const games = [
  {
    id: 'cold-orbit', genre: 'Orbital flight', stage: 'Wave',
    intro: 'Break the rocks into fragments, then clear every shard. Fire once and coast twice to land your first hit.',
    buttons: ['Turn','Turn','Thrust','Coast'],
    instructions: ['Rotate left or right in 15° steps.', 'Thrust in the direction you face.', 'Drift without firing.', 'Shoot along the dotted sight.'],
    tip: 'Fly through a diamond for four triple shots or six heavy shots. You can take your time aiming. Only firing spends a charge.'
  },
  {
    id: 'breakwater', genre: 'Brick breaker', stage: 'Wall',
    intro: 'Clear six walls. Line up your serve and follow the arrow to catch the ball. The dots show its return if you coast.',
    buttons: ['Move','Move','Fine left','Fine right'],
    instructions: ['Move 60 pixels left or right.', 'Move 30 pixels left.', 'Move 30 pixels right.', 'Serve, then coast with a still paddle.'],
    tip: 'Catch the ball near the paddle’s edge to bank it. Solid bricks take two hits. Catch the striped pickup for a wider paddle.'
  },
  {
    id: 'starboard', genre: 'Lunar pinball', stage: 'Set',
    intro: 'Launch up the right lane, then light all four bumpers for 500 points. Follow the trail to time your next flip.',
    buttons: ['Flip','Flip','Both','Coast'],
    instructions: ['Set launch power, then flip left or right.', 'Raise both flippers.', 'Lower the flippers and coast.', 'Launch, then nudge when available.'],
    tip: 'When a flipper darkens, tap that side to strike. Coast to roll a held ball towards the tip. Start with two nudges per ball.'
  },
]
const bits = Uint8Array.from(atob('WASM_BYTES'),x=>x.charCodeAt(0))
const vm = new WebAssembly.Instance(new WebAssembly.Module(bits),{}).exports
const memory = new Uint8Array(vm.memory.buffer)
const decoder = new TextDecoder()
function label(n) {
  const start=vm.label(n)
  return decoder.decode(memory.subarray(start,memory.indexOf(0,start)))
}
let active=0, confirmReset=false, remember=true
const best = games.map(({id})=>{
  try {
    const value=Number(localStorage.getItem('folio.arcade.best.'+id))
    if(Number.isSafeInteger(value) && value>=0 && value<=999999) return value
  } catch { remember=false }
  return 0
})
function record(score) {
  if(score>best[active]){
    best[active]=score
    if(remember) {
      try {localStorage.setItem('folio.arcade.best.'+games[active].id,String(score))}
      catch {remember=false}
    }
  }
  one('best-label').textContent=remember?'Browser best':'Session best'
  one('best').textContent=best[active]+' pts'
}

function armRestart(armed) {
  confirmReset=armed
  one('reset').textContent=armed?'Restart and lose this run?':'Restart game'
  one('reset').setAttribute('aria-pressed',String(armed))
  one('cancel').hidden=!armed
}

function describeField() {
  const {cue}=vm
  if (active===0) {
    const dx=cue(1), dy=cue(2)
    const bearing=(Math.round(Math.atan2(dx,-dy)*180/Math.PI)+360)%360
    return 'Facing '+cue(0)+' degrees clockwise from the top. Nearest rock at '+bearing+
      ' degrees, '+Math.round(Math.hypot(dx,dy))+' pixels away.'+(cue(3)?' In your sights.':'')
  }
  if (active===1) {
    const paddle=cue(0), target=cue(1), difference=target-paddle
    let direction='Paddle at '+paddle+'. '
    if (target<0) return direction+'Ball at height '+(512-cue(3))+' from the bottom.'
    if (Math.abs(difference)<=cue(2)) direction+='In reach. '
    return direction+(difference===0?'Ball centred.':'Landing '+Math.abs(difference)+' pixels '+
      (difference<0?'left':'right')+' of centre.')+' Ball at height '+(512-cue(3))+'.'
  }
  return 'Ball '+(cue(0)<150?'left':cue(0)>270?'right':'centre')+', '+
    (cue(2)?'descending':'rising')+', '+(512-cue(1))+' pixels from the bottom.'
}

function draw(action=-1,seed=0) {
  if(confirmReset) armRestart(false)
  const game=games[active], previous=vm.metric(0)
  const start=vm.play(active,action,seed)
  const data=frame.data
  for(let i=0;i<432*512;i++) {
    const black=memory[start+i],base=i*4
    data[base]=black?15:250;data[base+1]=black?37:249;data[base+2]=black?31:240;data[base+3]=255
  }
  ctx.putImageData(frame,0,0)
  const score=vm.metric(0), primary=label(2), turns=vm.metric(5), over=!!vm.metric(4)
  const launching=active===2 && primary==='Launch'
  const bonus=label(1)
  one('stage').textContent=game.stage+' '+vm.metric(2)
  one('score').textContent=score+' pts'
  one('life').textContent=(active===0?'Hull ':'Balls ')+vm.metric(1)
  one('bonus').textContent=bonus+(vm.metric(3)<0?'':' '+vm.metric(3))
  one('bonus').classList.toggle('active',active===0 && (bonus==='Pulse'||bonus==='Spread'))
  one('turn').textContent=turns
  one('signal').textContent=label(0)
  one('delta').textContent=action>=0 && score>previous?'+'+(score-previous):''
  record(score)
  for(const button of keys) {
    const i=Number(button.dataset.key)
    const text=i===4 ? primary : launching ? ['Less','More','Both','Coast'][i] : game.buttons[i]
    button.querySelector('span').textContent=text
    button.disabled=(i!==4 && over) || (launching && (i===2 || i===3))
    button.setAttribute('aria-label',['Left','Right','Up','Down','Space'][i]+' '+text)
    button.setAttribute('aria-keyshortcuts',['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','Space'][i])
  }
  const tactics='Turn '+turns+'. '+one('bonus').textContent+'. '+(over||launching?'':describeField())
  one('tactics').textContent=tactics
  board.setAttribute('aria-label',[label(3), one('stage').textContent, one('life').textContent, one('score').textContent, label(0), tactics].join(', '))
}
function select(i) {
  active=i
  const game=games[i]
  document.body.dataset.game=i
  tabs.forEach((el,j)=>el.setAttribute('aria-pressed',String(i===j)))
  one('title').textContent=tabs[i].textContent
  document.title=tabs[i].textContent+' · Folio Arcade'
  one('genre').textContent='0'+(i+1)+' / '+game.genre
  one('intro').textContent=game.intro
  one('guide').replaceChildren(...game.instructions.map((line,n)=>{
    const row=document.createElement('div'), keys=document.createElement('span')
    row.className='control'
    for(const key of [['←','→'],['↑'],['↓'],['Space']][n]) {
      const glyph=document.createElement('kbd')
      glyph.textContent=key
      keys.append(glyph)
    }
    row.append(keys,line)
    return row
  }))
  const emphasis=document.createElement('strong')
  emphasis.textContent='Tip. '
  one('tip').replaceChildren(emphasis,game.tip)
  draw()
}
function focusCabinet() {
  board.focus({ preventScroll: true })
  board.closest('.machine').scrollIntoView({block: 'nearest'})
}
function fromLink() {
  const index=games.findIndex(game=>'#'+game.id===location.hash)
  select(Math.max(0,index))
  if(index>=0) board.focus({preventScroll:true})
}
// Browsers can focus the native fragment after the first script has run.
// Restore play controls on arrival, preserving any deliberate Tab focus.
window.addEventListener('pageshow',()=>{
  if(tabs.includes(document.activeElement) && '#'+document.activeElement.id===location.hash)
    board.focus({preventScroll:true})
})
window.addEventListener('hashchange',fromLink)
tabs.forEach((el,i)=>el.onclick=e=>{
  if(hosted) history.replaceState(null,'','#'+games[i].id)
  select(i)
  if(e.detail)el.blur()
  else focusCabinet()
})
keys.forEach(el=>el.onclick=e=>{draw(Number(el.dataset.key));if(e.detail)el.blur()})
one('cancel').onclick=()=>{armRestart(false);one('reset').focus({preventScroll:true})}
one('reset').onclick=e=>{
  if(e.detail)one('reset').blur()
  if(!confirmReset){armRestart(true);return}
  draw(-1,1)
  focusCabinet()
}
document.addEventListener('keydown',e=>{
  if(e.altKey||e.ctrlKey||e.metaKey)return
  // A held activation key must never accept its own restart confirmation.
  if(e.repeat && (e.key==='Enter' || e.code==='Space') && e.target.closest('button,summary')){
    e.preventDefault()
    return
  }
  if(e.code==='Escape') {
    if(confirmReset) one('cancel').click()
    return
  }
  const n=['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','Space'].indexOf(e.code)
  if(n<0)return
  if(n===4 && e.target.closest('summary,button,a'))return
  e.preventDefault()
  if(e.repeat)return
  const target=keys.find(b=>Number(b.dataset.key)===n)
  if(target.disabled)return
  // A direction returns keyboard control to the playfield. Space must not
  // activate the previously focused tab or restart button after a turn.
  if (n !== 4 && e.target.closest('summary,button,a')) board.focus({ preventScroll: true })
  target.classList.add('pressed')
  draw(n)
})
for(const name of ['keyup','blur'])window.addEventListener(name,()=>keys.forEach(b=>b.classList.remove('pressed')))
fromLink()
