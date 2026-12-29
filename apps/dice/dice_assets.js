// Bakes the dice app's lettering into dice.bin and dice_assets.h: 1 to 20 and the percentile numbers for the dice in six fonts,
// and the Rubik text and signs of its screens. Usage: node dice_assets.js <url of a page that loads the fonts> <out dir>
const {chromium}=require(process.env.PLAYWRIGHT||'playwright');const fs=require('fs');
const [,,url,out]=process.argv;
(async()=>{const b=await chromium.launch();const p=await b.newPage();p.on('pageerror',e=>console.log('ERR',e.message));await p.goto(url);
const r=await p.evaluate(async()=>{
 const b64=u=>{let o='';for(let i=0;i<u.length;i+=32768)o+=String.fromCharCode.apply(null,u.subarray(i,i+32768));return btoa(o)};
 const mk=(w,h)=>{const c=document.createElement('canvas');c.width=w;c.height=h;return c.getContext('2d',{willReadFrequently:true})};
 const alpha=(c,w,h)=>{const d=c.getImageData(0,0,w,h).data,a=new Uint8Array(w*h);for(let i=0;i<a.length;i++)a[i]=d[i*4+3];return a};
 const FACES=[['slab','400','"Alfa Slab One"'],['roman','800','Cinzel'],['gothic','700','"Grenze Gotisch"'],['rune','400','Metamorphous'],['tech','800','Orbitron'],['uncial','400','"Uncial Antiqua"']];
 for(const [,w,f] of FACES)await document.fonts.load(`${w} 100px ${f}`,'0123456789');for(const w of [500,700])await document.fonts.load(`${w} 30px Rubik`,'d20');
 const NUMS=[...[...Array(20)].map((_,i)=>i+1),'0','00',30,40,50,60,70,80,90]; // the last ones are for the percentile dice
 const t=mk(8,8),box=m=>[m.actualBoundingBoxLeft,m.actualBoundingBoxRight,m.actualBoundingBoxAscent,m.actualBoundingBoxDescent];
 const nums=FACES.map(([id,w,f])=>{t.font=`${w} 100px ${f}`;const e=box(t.measureText('8')),eh=e[2]+e[3];
  return{id,eh,n:NUMS.map(n=>{const [L,R,A,B]=box(t.measureText(String(n))),s=(n>0&&n<7?92:n>0&&n<9?58:52)/eh,W=(R+L)*s,H=(A+B)*s,line=n===6||n===9,cw=Math.ceil(W)+4,ch=Math.ceil(H+(line?19*s:0))+4,c=mk(cw,ch);
   c.translate(cw/2,2+H/2);c.scale(s,s);c.font=t.font;c.fillStyle='#fff';c.fillText(String(n),(L-R)/2,(A-B)/2);if(line)c.fillRect(-(R+L)*.45,(A+B)/2+9,(R+L)*.9,10);
   return{w:cw,h:ch,cy:2+H/2,s,wide:R+L,d:b64(alpha(c,cw,ch))}})}});
 // text of the screens. Heights follow the browser's line box, so a line's middle is where the design has it
 const letters=' 0123456789'+[...new Set('EmberCasinoFrostArcaneNeonForestMineYourownDieInkFontofUseDesignitSaveDonePercentile')].sort().join('');
 const fonts=[['26_5',26,500,letters],['30_5',30,500,'d0123456789%'],['32_7',32,700,letters],['34_7',34,700,'d0123456789'],['44_7',44,700,letters],['48_7',48,700,'0123456789'],['60_7',60,700,'0123456789…']].map(([name,size,wt,set])=>{
  const f=`${wt} ${size}px Rubik`,h=Math.ceil(size*1.36);t.font=f;const adv=c=>t.measureText(c).width,G=[...set].map(c=>{const w=Math.ceil(adv(c))+7,ph=[0,.5].map(x=>{const k=mk(w,h);k.font=f;k.fillStyle='#fff';k.fillText(c,3+x,h/2+size*.3425);return alpha(k,w,h)});
   let y0=h,y1=0;for(const a of ph)for(let i=0;i<a.length;i++)if(a[i]){const y=i/w|0;y0=Math.min(y0,y);y1=Math.max(y1,y+1)}if(y1<=y0)y0=y1=0;
   return{c:c==='…'?3:c.charCodeAt(0),w,y0,h:y1-y0,adv:adv(c),d:ph.map(a=>b64(a.slice(y0*w,y1*w)))}});
  const kern=[];for(const x of set)for(const y of set){const k=t.measureText(x+y).width-adv(x)-adv(y);if(Math.abs(k)>.04)kern.push([x,y].map(c=>c==='…'?3:c.charCodeAt(0)).concat(Math.round(k*32)))}
  return{name,h,G,kern}});
 const img=[],sign=(name,w,path,lw=4)=>{const c=mk(w,w);c.lineWidth=lw;c.lineCap=c.lineJoin='round';c.strokeStyle='#fff';c.stroke(new Path2D(path));img.push({name,w,h:w,d:b64(alpha(c,w,w))})};
 sign('prev',32,'M20 6L10 16L20 26');sign('next',32,'M12 6L22 16L12 26');sign('close',36,'M9 9L27 27M27 9L9 27');sign('fewer',36,'M7 18L29 18');sign('more',36,'M7 18L29 18M18 7L18 29');
 FACES.forEach(([id,w,f])=>{const c=mk(60,44);c.font=`${w} 36px ${f}`;const m=c.measureText('20');c.fillStyle='#fff';c.fillText('20',30-m.width/2,22+(m.fontBoundingBoxAscent-m.fontBoundingBoxDescent)/2);img.push({name:'font_'+id,w:60,h:44,d:b64(alpha(c,60,44))})});
 return{nums,fonts,img}});
await b.close();
const chunks=[];let off=0;const un=s=>Buffer.from(s,'base64');const add=buf=>{const pad=(4-off%4)%4;if(pad){chunks.push(Buffer.alloc(pad));off+=pad}const o=off;chunks.push(buf);off+=buf.length;return o};
const rle=d=>{const o=[];for(let i=0,j;i<d.length;i=j){j=i+1;const v=d[i];if(v===0||v===255){while(j<d.length&&d[j]===v&&j-i<64)j++;o.push((v?64:0)|j-i-1)}else{while(j<d.length&&d[j]!==0&&d[j]!==255&&j-i<128)j++;o.push(128|j-i-1,...d.subarray(i,j))}}return Buffer.from(o)}; // the numbers are mostly clear or full
const hdr=Buffer.alloc(16+r.fonts.length*20+r.img.length*8+r.nums.length*(4+29*20));add(hdr);
hdr.write('DIC3',0);hdr.writeUInt32LE(r.fonts.length,4);hdr.writeUInt32LE(r.img.length,8);let o=16;
for(const f of r.fonts){const gt=Buffer.alloc(f.G.length*16);f.G.forEach((g,i)=>{const q=i*16;gt.writeUInt8(g.c,q);gt.writeUInt8(g.w,q+1);gt.writeUInt8(g.y0,q+2);gt.writeUInt8(g.h,q+3);gt.writeUInt32LE(Math.round(g.adv*256),q+4);gt.writeUInt32LE(add(un(g.d[0])),q+8);gt.writeUInt32LE(add(un(g.d[1])),q+12)});
 const kt=Buffer.alloc(f.kern.length*4);f.kern.sort((a,b)=>a[0]-b[0]||a[1]-b[1]).forEach((k,i)=>{kt.writeUInt8(k[0],i*4);kt.writeUInt8(k[1],i*4+1);kt.writeInt16LE(k[2],i*4+2)});
 hdr.writeUInt32LE(f.h,o);hdr.writeUInt32LE(f.G.length,o+4);hdr.writeUInt32LE(add(gt),o+8);hdr.writeUInt32LE(f.kern.length,o+12);hdr.writeUInt32LE(add(kt),o+16);o+=20}
for(const s of r.img){hdr.writeUInt16LE(s.w,o);hdr.writeUInt16LE(s.h,o+2);hdr.writeUInt32LE(add(un(s.d)),o+4);o+=8}
for(const f of r.nums){hdr.writeFloatLE(f.eh,o);o+=4;for(const n of f.n){hdr.writeUInt16LE(n.w,o);hdr.writeUInt16LE(n.h,o+2);hdr.writeFloatLE(n.cy,o+4);hdr.writeFloatLE(n.s,o+8);hdr.writeFloatLE(n.wide,o+12);hdr.writeUInt32LE(add(rle(un(n.d))),o+16);o+=20}}
fs.writeFileSync(out+'/dice.bin',Buffer.concat(chunks));
fs.writeFileSync(out+'/dice_assets.h',`// Written by dice_assets.js.\n#pragma once\nenum { ${r.img.map(s=>'DI_'+s.name.toUpperCase()).join(', ')}, DICE_IMGS };\nenum { ${r.fonts.map((f,i)=>`R${f.name}`).join(', ')}, DICE_FONTS };\n`);
console.log('bytes',off)})();
