// SPDX-License-Identifier: GPL-3.0-only
// An original one-bit landscape drawn on the reader's simulated screen.
export function landscape(canvas) {
  const c = canvas.getContext('2d')
  const ink = '#18382e', paper = '#f5f5e9'
  const rect = (x,y,w,h,colour=ink) => {
    c.fillStyle = colour
    c.fillRect(Math.floor(x),Math.floor(y),w,h)
  }
  let seed = 719
  const random = () => ((seed = (seed * 16807)%2147483647)/2147483647)
  rect(0,0,112,111,paper)
  for(let y=0;y<111;y++) for(let x=0;x<112;x++){
    if((x-75)**2+(y-30)**2<16**2) rect(x,y,1,1,'#dc8a34')
    const peak=27 + Math.abs(x-39)*.83+Math.sin(x*.6)*2+Math.cos(x*.32)
    const far=43 + Math.cos(x*.087)*10+Math.cos(x*.56)*2
    if (y>Math.min(peak,far) && y<73){
      const ridge=(y-peak)>Math.abs(40-x)*.4
      if (random()<(ridge?.38:.13) || Math.abs(y-peak)<1.2 || Math.abs(y-far)<1)
        rect(x,y,1,1,ink)
      else rect(x,y,1,1,paper)
    }
  }
  for (const [x,y] of [[12,18],[45,9],[90,22]]) {
    rect(x,y,18,1);rect(x+4,y-2,10,2);rect(x+6,y-4,5,2)
  }
  for (const [x,y] of [[20,30],[27,24],[51,16]]) {
    rect(x,y,2,1);rect(x+2,y+1,1,1);rect(x+3,y,2,1)
  }
  const pine=(x,y,h)=>{
    rect(x,y-h,1,h)
    for(let t=0;t<h*.87;t++) {
      const r=Math.floor(t*.23*(1-(t%5)*.135))
      rect(x-r,y-h+t,2*r+1,1)
    }
  }
  for(let x=0;x<112;x++){
    const h=Math.round(64+4*Math.sin(x*.046-1.4)+2*Math.cos(x*.09))
    rect(x,h,1,74-h)
    if(x%3===0)pine(x,h+1,3+Math.floor(random()*8))
  }
  for(let x=0;x<110;x++)rect(random()*112,75+random()*30,1+Math.floor(random()*10),1)
  for(let x=0;x<112;x++)rect(x,Math.round(101+6*Math.sin(x*.04)-Math.abs(42-x)*.16-random()*2),1,25)
  for(const [x,y,h] of [[3,96,48],[17,101,63],[28,101,37],[35,107,26],[86,101,31],[97,98,52],[109,91,72]])pine(x,y,h)
}
