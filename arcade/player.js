'use strict'
const one = id => document.getElementById(id)
if(location.pathname==='/arcade.html' && /^https?:$/.test(location.protocol)) one('back').hidden=false
const tabs = Array.from(document.querySelectorAll('nav button'))
const keys = Array.from(document.querySelectorAll('[data-key]'))
const board = document.querySelector('canvas')
const ctx = board.getContext('2d', {alpha:false})
const frame = ctx.createImageData(432,512)
const names = ['Wave','Wall','Set']
const intro = [
  'Turn the ship, burn your engines and blast the moving rocks. The little dots in front of your nose show where you’re aiming.',
  'Cut through six breakwaters. Line up a serve, then meet the returning ball with the moving paddle.',
  'Launch a ball into orbit. Light all four bumpers on the same set for a 500 point bonus.'
]
const guide = [
  'Fire, then coast twice to see the first rock split. Tap ↑ to thrust, then ↓ to coast. You keep drifting as you turn and shoot. Cross an edge to wrap around. Fly over a diamond for four spread volleys or six heavy shots. Moving never spends ammunition.',
  'Left and right slide the paddle. Up and down make smaller moves. Serve, then use Coast to advance without moving the paddle. Hit near the edge to cut a steeper angle. A striped pickup widens your paddle. Solid bricks need two hits.',
  'Set launch power with ← and →. Launch, then coast with ↓. When the ball gets close, use ← or → for a single flipper, or ↑ for both. Save your two nudges for a near miss. The trail shows where the ball came from.'
]
const controls = [['Turn','Turn','Thrust','Coast'],['Move','Move','Fine left','Fine right'],['Flip','Flip','Both','Coast']]
const bits = Uint8Array.from(atob('WASM_BYTES'),x=>x.charCodeAt(0))
const vm = new WebAssembly.Instance(new WebAssembly.Module(bits),{}).exports
const memory = new Uint8Array(vm.memory.buffer)
const decoder = new TextDecoder()
function label(n){
  const start=vm.label(n)
  return decoder.decode(memory.subarray(start,memory.indexOf(0,start)))
}
let active=0, confirmReset=false
function draw(action=-1,seed=0){
  confirmReset=false
  one('reset').textContent='Start a new run'
  const start=vm.play(active,action,seed)
  const data=frame.data
  for(let i=0;i<432*512;i++) {
    const black=memory[start+i],base=i*4
    data[base]=black?15:250;data[base+1]=black?37:249;data[base+2]=black?31:240;data[base+3]=255
  }
  ctx.putImageData(frame,0,0)
  one('stage').textContent=names[active]+' '+vm.metric(2)
  one('score').textContent=vm.metric(0)+' pts'
  one('life').textContent=(active===0?'Hull ':'Balls ')+vm.metric(1)
  one('bonus').textContent=label(1)+(vm.metric(3)<0?'':' '+vm.metric(3))
  one('turn').textContent='Turn '+String(vm.metric(5)).padStart(3,'0')+'  /  Time waits for you'
  one('signal').textContent=label(0)
  const primary=label(2)
  for(const button of keys){
    const i=Number(button.dataset.key)
    const text=i===4?primary:active===2&&primary==='Launch'&&i<2?['Less','More'][i]:controls[active][i]
    button.querySelector('span').textContent=text
    button.disabled=i!==4&&!!vm.metric(4)
    button.setAttribute('aria-label',['Left','Right','Up','Down','Space'][i]+' '+text)
  }
  board.setAttribute('aria-label',label(3)+', '+one('score').textContent+', '+label(0))
}
function select(i){
  active=i
  tabs.forEach((el,j)=>el.setAttribute('aria-pressed',String(i===j)))
  one('title').textContent=tabs[i].textContent
  one('intro').textContent=intro[i]
  one('guide').textContent=guide[i]
  draw()
}
tabs.forEach((el,i)=>el.onclick=e=>{select(i);if(e.detail)el.blur()})
keys.forEach(el=>el.onclick=e=>{draw(Number(el.dataset.key));if(e.detail)el.blur()})
one('reset').onclick=e=>{
  if(e.detail)one('reset').blur()
  if(!confirmReset){confirmReset=true;one('reset').textContent='Discard this run and restart?';return}
  draw(-1,1)
}
document.addEventListener('keydown',e=>{
  if(e.altKey||e.ctrlKey||e.metaKey)return
  const n=['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','Space'].indexOf(e.code)
  if(n<0||(n===4&&e.target.closest('summary, button')))return
  e.preventDefault()
  if(e.repeat)return
  const target=keys.find(b=>Number(b.dataset.key)===n)
  if(target.disabled)return
  target.classList.add('pressed')
  draw(n)
})
for(const name of ['keyup','blur'])window.addEventListener(name,()=>keys.forEach(b=>b.classList.remove('pressed')))
select(0)
