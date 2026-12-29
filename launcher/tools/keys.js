// Draws the keyboard's letters in two sizes into main/keys.bin; the launcher scales them from there.
// Usage: node keys.js <out dir>   (needs the network for the Figtree font)
// File: "KEY1", then for every picture { u16 size, pad, then twice { u16 w, h; i16 cx, cy (1/16 px, where the middle of the letter is); u32 offset } }, then 8-bit pixels.
// Pictures: characters 33 to 126, then Aa, 123, abc, #+=, the space mark, and a soft round shadow.
const {chromium}=require(process.env.PLAYWRIGHT||'playwright');const fs=require('fs');
(async()=>{const b=await chromium.launch();const p=await b.newPage();await p.setContent('<link rel=stylesheet href="https://fonts.googleapis.com/css2?family=Figtree:wght@600&display=block"><p style="font:600 40px Figtree">Aa');
const r=await p.evaluate(async()=>{const got=await document.fonts.load('600 104px Figtree','Aa');if(!got.length)throw Error('no Figtree');
 const list=[...Array(94)].map((_,i)=>[String.fromCharCode(33+i),104]).concat([['Aa',52],['123',52],['abc',52],['#+=',52],['space',52],['shadow',64]]);
 return list.map(([s,size])=>({size,l:[size,size/2].map(z=>{
  if(s==='shadow'){const a=[];for(let y=0;y<z;y++)for(let x=0;x<z;x++){const d=Math.hypot(x+.5-z/2,y+.5-z/2)/(z/2-1);const t=Math.max(0,1-d);a.push(Math.round(255*t*t*(3-2*t)))}return{w:z,h:z,cx:z/2,cy:z/2,a}}
  const c=document.createElement('canvas'),W=c.width=z*4,H=c.height=z*2,g=c.getContext('2d');g.fillStyle=g.strokeStyle='#fff';
  if(s==='space'){g.lineWidth=z*.1;g.beginPath();g.moveTo(W/2-z*.42,H/2-z*.12);g.lineTo(W/2-z*.42,H/2+z*.12);g.lineTo(W/2+z*.42,H/2+z*.12);g.lineTo(W/2+z*.42,H/2-z*.12);g.stroke()}
  else{g.font=`600 ${z}px Figtree`;g.textAlign='center';g.textBaseline='middle';g.fillText(s,W/2,H/2+z*.04)}
  const d=g.getImageData(0,0,W,H).data;let x0=W,x1=0,y0=H,y1=0;for(let y=0;y<H;y++)for(let x=0;x<W;x++)if(d[(y*W+x)*4+3]){x0=Math.min(x0,x);x1=Math.max(x1,x);y0=Math.min(y0,y);y1=Math.max(y1,y)}
  x0--;y0--;x1+=2;y1+=2;const a=[];for(let y=y0;y<y1;y++)for(let x=x0;x<x1;x++)a.push(d[(y*W+x)*4+3]);return{w:x1-x0,h:y1-y0,cx:W/2-x0,cy:H/2-y0,a}})}))});
await b.close();
const head=Buffer.alloc(4+r.length*28);head.write('KEY1');const px=[];let at=head.length;
r.forEach((k,i)=>{let o=4+i*28;head.writeUInt16LE(k.size,o);o+=4;for(const l of k.l){head.writeUInt16LE(l.w,o);head.writeUInt16LE(l.h,o+2);head.writeInt16LE(Math.round(l.cx*16),o+4);head.writeInt16LE(Math.round(l.cy*16),o+6);head.writeUInt32LE(at,o+8);o+=12;px.push(Buffer.from(l.a));at+=l.a.length}});
fs.writeFileSync(process.argv[2]+'/keys.bin',Buffer.concat([head,...px]));console.log(r.length,'pictures',at,'bytes')})();
