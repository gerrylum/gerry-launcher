// Bakes the mockup's fonts, icons, clock digits and wallpapers into main/assets.bin and main/assets.h.
// Usage: node assets.js <url of the mockup> <out dir>
const {chromium}=require(process.env.PLAYWRIGHT||'playwright');const fs=require('fs');
const [,,url,out]=process.argv; // Dice is not baked in: its icon is in apps/dice/icon.bin
(async()=>{const b=await chromium.launch();const p=await b.newPage({viewport:{width:1200,height:1000}});p.on('pageerror',e=>console.log('ERR',e.message));
await p.goto(url);await p.waitForTimeout(3000);await p.evaluate(()=>{self.requestAnimationFrame=()=>0});
const r=await p.evaluate(()=>{
 const b64=u=>{let o='';for(let i=0;i<u.length;i+=32768)o+=String.fromCharCode.apply(null,u.subarray(i,i+32768));return btoa(o)};
 const scaled=(s,w)=>{const h=Math.round(w*s.h/s.w),c=mk(s.w,s.h),im=c.createImageData(s.w,s.h);im.data.set(s.d);c.putImageData(im,0,0);const e=mk(w,h);e.imageSmoothingQuality='high';e.drawImage(c.canvas,0,0,w,h);return{w,h,d:b64(new Uint8Array(e.getImageData(0,0,w,h).data.buffer))}};
 const sky=Object.keys(SKY).flatMap(k=>[72,96].map(w=>({name:'SKY_'+k+(w===96?'_96':''),w,h:w,d:b64(spr['sky-'+k+w].d.filter((_,i)=>i%4===3))})));
 const mine=APPS.filter(a=>a.name!=='Dice'),img=[],add=(name,id,w)=>img.push({name,...scaled(spr[id],w)});
 for(const a of mine)for(let w=40;w<=78;w+=2)add(w===40?'APP_'+a.id:'',a.id,w);
 for(const k of ['wifi','bt','bell'])for(const c of 'wk')add(k+'_'+c,k+'-'+c,38);
 for(const k of ['sun','vol'])add(k,k+'-k',34);
 add('art_80','art',80);add('art_144','art',144);
 add('prev','prev-w',44);add('next','next-w',44);add('play','play-k',38);add('pause','pause-k',38);add('lamp_w','lights-w',46);add('lamp_k','lights-k',46);add('mic','voice-k',38);
 for(let i=0;i<3;i++){thumb(i);add(i?'':'thumb','th'+i,100)}
 // clock digits, cropped to the rows that hold ink
 const dig=[...'0123456789:'].map(c=>{const g=glyphs[c];let y0=g.h,y1=0;for(let i=0;i<g.a.length;i++)if(g.a[i]){const y=i/g.w|0;y0=Math.min(y0,y);y1=Math.max(y1,y+1)}
   const s=y0*g.w,e=y1*g.w,q=v=>Math.round(v*127)&255,u=new Uint8Array((e-s)*3);u.set(g.a.subarray(s,e));for(let i=s;i<e;i++){u[e-s+i-s]=q(g.nx[i]);u[(e-s)*2+i-s]=q(g.ny[i])}return{w:g.w,h:y1-y0,oy:y0,d:b64(u)}});
 const all=[...Array(95)].map((_,i)=>String.fromCharCode(32+i)).concat('°','’'),big=[...'0123456789:-°'];
 const fonts=[[20,500],[20,600],[21,500],[21,600],[22,500],[22,600],[22,700],[23,500],[23,600],[24,600],[25,600],[26,600],[28,700],[30,700],[50,600],[68,600],[104,600]].map(([size,wt])=>{
   const set=size>40?big:all,f=`${wt} ${size}px ${FONT}`,t=mk(8,8);t.font=f;const h=Math.ceil(size*1.36),adv=c=>t.measureText(c).width,G=set.map(c=>{const w=Math.ceil(adv(c))+7,ph=[0,.5].map(x=>{const k=mk(w,h);k.font=f;k.textBaseline='middle';k.fillStyle='#fff';k.fillText(c,3+x,h/2+size*.04);const d=k.getImageData(0,0,w,h).data,a=new Uint8Array(w*h);for(let i=0;i<a.length;i++)a[i]=d[i*4+3];return a});
     let y0=h,y1=0;for(const a of ph)for(let i=0;i<a.length;i++)if(a[i]){const y=i/w|0;y0=Math.min(y0,y);y1=Math.max(y1,y+1)}if(y1<=y0){y0=0;y1=0}
     return{c:c==='°'?1:c==='’'?2:c.charCodeAt(0),w,y0,h:y1-y0,adv:adv(c),d:ph.map(a=>b64(a.slice(y0*w,y1*w)))}});
   const kern=[];if(size<40)for(const x of set)for(const y of set){const k=t.measureText(x+y).width-adv(x)-adv(y);if(Math.abs(k)>.04)kern.push([x,y].map(c=>c==='°'?1:c==='’'?2:c.charCodeAt(0)).concat(Math.round(k*32)))}
   return{size,wt,h,G,kern}});
 return{img,sky,dig,fonts,walls:WALLS.map(w=>{bakeWall(w);return[b64(new Uint8Array(w.bg.buffer)),b64(new Uint8Array(w.fr.buffer))]}),tints:APPS.filter(a=>a.name!=='Dice').map(a=>[a.id,a.name,...a.tint])}});
await b.close();
const chunks=[];let off=0;const add=(buf,al=4)=>{const pad=(al-off%al)%al;if(pad){chunks.push(Buffer.alloc(pad));off+=pad}const o=off;chunks.push(buf);off+=buf.length;return o};
const BAY=[0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5],un=s=>Buffer.from(s,'base64');
const to565=(d,w,dither)=>{const n=d.length/4,o=Buffer.alloc(n*2);for(let i=0;i<n;i++){const x=i%w,y=i/w|0,q=dither?BAY[(y&3)*4+(x&3)]:7,c=(v,s)=>Math.min(255,v+(q>>(s===5?1:2)));
  o.writeUInt16LE((c(d[i*4],5)>>3)<<11|(c(d[i*4+1],6)>>2)<<5|c(d[i*4+2],5)>>3,i*2)}return o};
// header: magic, image count, digit count, font count, then 6 wallpaper offsets, then the tables
const nk=r.fonts.reduce((s,f)=>s+f.kern.length,0),ng=r.fonts.reduce((s,f)=>s+f.G.length,0);
const hdr=Buffer.alloc(64+(r.img.length+r.sky.length+r.dig.length)*12+r.fonts.length*20);add(hdr);
hdr.write('GLA1',0);[r.img.length+r.sky.length,r.dig.length,r.fonts.length].forEach((v,i)=>hdr.writeUInt32LE(v,4+i*4));
let o=64;const rec=(w,h,x,at)=>{hdr.writeUInt16LE(w,o);hdr.writeUInt16LE(h,o+2);hdr.writeUInt32LE(x,o+4);hdr.writeUInt32LE(at,o+8);o+=12};
for(const s of r.img){const d=un(s.d),c=to565(d,s.w,0),a=Buffer.alloc(s.w*s.h);for(let k=0;k<a.length;k++)a[k]=d[k*4+3];rec(s.w,s.h,(c.length+3)&~3,add(Buffer.concat([c,Buffer.alloc((4-c.length%4)%4),a])))}
const skyAt=o;o+=r.sky.length*12;for(const s of r.dig)rec(s.w,s.h,s.oy,add(un(s.d)));
const copied=off; // everything up to here is copied to PSRAM; weather pictures, fonts and wallpapers are read from flash
{const back=o;o=skyAt;for(const s of r.sky)rec(s.w,s.h,0,add(un(s.d)));o=back}
for(const f of r.fonts){const gt=Buffer.alloc(f.G.length*16);f.G.forEach((g,i)=>{const q=i*16;gt.writeUInt8(g.c,q);gt.writeUInt8(g.w,q+1);gt.writeUInt8(g.y0,q+2);gt.writeUInt8(g.h,q+3);gt.writeUInt32LE(Math.round(g.adv*256),q+4);gt.writeUInt32LE(add(un(g.d[0])),q+8);gt.writeUInt32LE(add(un(g.d[1])),q+12)});
  const kt=Buffer.alloc(f.kern.length*4);f.kern.sort((a,b)=>a[0]-b[0]||a[1]-b[1]).forEach((k,i)=>{kt.writeUInt8(k[0],i*4);kt.writeUInt8(k[1],i*4+1);kt.writeInt16LE(k[2],i*4+2)});
  hdr.writeUInt16LE(f.size*10+f.wt/100,o);hdr.writeUInt16LE(f.h,o+2);hdr.writeUInt32LE(f.G.length,o+4);hdr.writeUInt32LE(add(gt),o+8);hdr.writeUInt32LE(f.kern.length,o+12);hdr.writeUInt32LE(add(kt),o+16);o+=20}
r.walls.forEach((w,i)=>w.forEach((s,k)=>hdr.writeUInt32LE(add(to565(un(s),368,1),64),16+(i*2+k)*4)));
hdr.writeUInt32LE(copied,40);
fs.writeFileSync(out+'/assets.bin',Buffer.concat(chunks));
const names=r.img.concat(r.sky).map((s,i)=>s.name&&`IMG_${s.name.toUpperCase()} = ${i}`).filter(Boolean);
fs.writeFileSync(out+'/assets.h',`// Written by tools/assets.js. App icons come in 20 sizes each, 40 to 78 px in steps of 2.\n#pragma once\nenum { ${names.join(', ')}, IMG_COUNT = ${r.img.length+r.sky.length} };\n#define DIGITS 11 // 0 to 9 and the colon\n#define FONTS ${r.fonts.length}\n`+
 r.fonts.map((f,i)=>`#define F${f.size}_${f.wt/100} ${i}\n`).join('')+`#define APPS ${r.tints.length}\nstatic const struct { const char *name; uint8_t r, g, b, a; } APP[APPS] = {\n${r.tints.map(t=>`    { "${t[1]}", ${t[2]}, ${t[3]}, ${t[4]}, ${Math.round(t[5]*255)} },`).join('\n')}\n};\n`);
console.log('bytes',off,'copied',copied,'images',r.img.length,'glyphs',ng,'kern',nk);
})();
