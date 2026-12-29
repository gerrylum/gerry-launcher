// Records real launcher frames from the mockup into main/trace.bin.
// Usage: node export.js <url of the mockup> <out dir> <reference dir>
const {chromium}=require(process.env.PLAYWRIGHT||'playwright');const fs=require('fs');
const [,,url,out,ref]=process.argv;
(async()=>{const b=await chromium.launch();const p=await b.newPage({viewport:{width:1200,height:1000}});p.on('pageerror',e=>console.log('ERR',e.message));
await p.goto(url);await p.waitForTimeout(3000);await p.evaluate(()=>{self.requestAnimationFrame=()=>0});
const r=await p.evaluate(()=>{
 let t=performance.now()+1e5;const wall=new Date(2026,11,28,21,8).getTime();st.play=false;
 const b64=u=>{let o='';for(let i=0;i<u.length;i+=32768)o+=String.fromCharCode.apply(null,u.subarray(i,i+32768));return btoa(o)};const gest=[],refs=[];let G=null,cap=null;
 const real={};for(const n of ['drawGlass','drawRR','drawArc','drawMask','drawSprite','drawGlassGlyph'])real[n]=self[n];
 const capture=it=>{let a;for(const n in real)self[n]=(...x)=>{a=[n,...x.slice(1)]};it.draw(it.b);Object.assign(self,real);return a};
 const hit=(a,b)=>a[0]<b[2]&&b[0]<a[2]&&a[1]<b[3]&&b[1]<a[3];
 const f=()=>{t+=1000/60;const q=frame(1/60,t,wall,true);if(G&&q.px){const lb=lens&&q.rects.some(r=>hit(r,lens.b))?lens:null,ops=[];
   for(const it of L)if(q.rects.some(r=>hit(r,it.b))||lb&&hit(it.b,lb.b))ops.push({b:it.b,a:capture(it)});
   G.frames.push({rects:q.rects,ops,lens:lb&&{b:lb.b,p:lb.p},light:[light.x,light.y]});
   if(G.frames.length%9===5)refs.push({g:gest.length-1,f:G.frames.length-1,px:b64(new Uint8Array(fb.buffer))})}};
 const run=n=>{while(n--)f()};
 const swipe=(p,ms)=>{const n=Math.round(ms/16.7);touchDown(p[0],p[1],t);for(let i=1;i<=n;i++){touchMove(p[0]+(p[2]-p[0])*i/n,p[1]+(p[3]-p[1])*i/n,t);f()}touchUp()};
 const go=(name,fn)=>{G={name,frames:[]};gest.push(G);extra=[[0,0,W,H]];f();fn();G=null};
 run(40);
 go('Paging cards',()=>{swipe([300,262,70,258],220);run(60)});
 go('App sheet up',()=>{swipe([184,390,190,120],240);run(70)});
 go('Finger lens',()=>{swipe([60,140,300,146],1000);run(30)});
 go('App sheet down',()=>{swipe([184,100,184,380],240);run(70)});
 go('Quick controls',()=>{swipe([184,30,180,290],240);run(70)});S.ctl.t=0;run(90);
 go('Open app',()=>{openApp(0);run(70)});
 go('Leave app',()=>{swipe([184,430,184,170],260);run(80)});
 go('Tilt',()=>{for(let i=0;i<40;i++){st.tilt=[Math.sin(i/10),.2];f()}});
 // assets
 const wallB=Array.from(new Uint8Array(bg.buffer)),blurB=Array.from(new Uint8Array(fr.buffer)),A=[],ids=new Map();
 const asset=(k,o)=>{if(!ids.has(k)){ids.set(k,A.length);A.push(o())}return ids.get(k)};
 let n=0;const uid=o=>o.__u??=++n,use={};
 for(const g of gest)for(const q of g.frames)for(const o of q.ops)if(o.a[0]==='drawSprite'){const k=o.a[1].id+'|'+o.a[4];use[k]=(use[k]||0)+1}
 const scaled=(s,w)=>{const h=Math.round(w*s.h/s.w),c=mk(s.w,s.h),im=c.createImageData(s.w,s.h);im.data.set(s.d);c.putImageData(im,0,0);const e=mk(w,h);e.imageSmoothingQuality='high';e.drawImage(c.canvas,0,0,w,h);return{t:3,w,h,d:Array.from(e.getImageData(0,0,w,h).data)}};
 for(const g of gest)for(const q of g.frames)for(const o of q.ops){const a=o.a;
  if(a[0]==='drawMask')a[1]=asset('m'+uid(a[1]),()=>({t:1,w:a[1].w,h:a[1].h,d:Array.from(a[1].a)}));
  else if(a[0]==='drawGlassGlyph'){const y=a[1];a[1]=asset('g'+uid(y),()=>({t:2,w:y.w,h:y.h,d:[...y.a,...Array.from(y.nx,v=>Math.round(v*127)&255),...Array.from(y.ny,v=>Math.round(v*127)&255)]}))}
  else if(a[0]==='drawSprite'){const s=a[1],w=a[4];if(w%1===0&&w>1){a[1]=asset('s'+s.id+w,()=>scaled(s,w));a[0]='blit'}else a[1]=asset('S'+s.id,()=>({t:3,w:s.w,h:s.h,d:Array.from(s.d)}))}}
 const font={};for(const [k,sz,wt] of [['a',20,600],['b',30,700]])font[k]=[...Array(95)].map((_,i)=>{const m=textMask(String.fromCharCode(32+i),sz,wt);return asset('f'+k+i,()=>({t:1,w:m.w,h:m.h,d:Array.from(m.a)}))});
 return{gest,refs,wallB,blurB,A,font}});
await b.close();
const chunks=[];let off=0;const add=buf=>{const o=off;chunks.push(buf);off+=buf.length;const pad=(4-off%4)%4;if(pad){chunks.push(Buffer.alloc(pad));off+=pad}return o};
const BAY=[0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5];
const to565=(d,w,dither)=>{const n=d.length/4,o=Buffer.alloc(n*2);for(let i=0;i<n;i++){const x=i%w,y=i/w|0,q=dither?BAY[(y&3)*4+(x&3)]:7,c=(v,s)=>Math.min(255,v+(q>>(s-5===0?1:2))) ;
  o.writeUInt16LE((c(d[i*4],5)>>3)<<11|(c(d[i*4+1],6)>>2)<<5|c(d[i*4+2],5)>>3,i*2)}return o};
const hdr=Buffer.alloc(64+r.A.length*12+r.gest.length*28);add(hdr);
hdr.write('GLB1',0);hdr.writeUInt32LE(add(to565(r.wallB,368,1)),4);hdr.writeUInt32LE(add(to565(r.blurB,368,1)),8);hdr.writeUInt32LE(r.A.length,12);hdr.writeUInt32LE(r.gest.length,16);hdr.writeUInt32LE(r.font.a[0],20);hdr.writeUInt32LE(r.font.b[0],24);
r.A.forEach((a,i)=>{let d=Buffer.from(a.d);if(a.t===3){const al=Buffer.alloc(a.w*a.h);for(let k=0;k<al.length;k++)al[k]=a.d[k*4+3];const c=to565(a.d,a.w,0),pad=Buffer.alloc((4-c.length%4)%4);d=Buffer.concat([c,pad,al])}
  const o=64+i*12;hdr.writeUInt16LE(a.w,o);hdr.writeUInt16LE(a.h,o+2);hdr.writeUInt32LE(a.t,o+4);hdr.writeUInt32LE(add(d),o+8)});
const T={drawGlass:0,drawRR:1,drawMask:2,blit:3,drawSprite:4,drawGlassGlyph:5};let nop=0;
r.gest.forEach((g,gi)=>{const bufs=[];for(const f of g.frames){const h=Buffer.alloc(8);h.writeUInt16LE(f.rects.length,0);h.writeUInt16LE(f.ops.length,2);h.writeUInt8(f.lens?1:0,4);h.writeInt8(Math.round(f.light[0]*100),5);h.writeInt8(Math.round(f.light[1]*100),6);bufs.push(h);
  if(f.lens){const q=Buffer.alloc(28);f.lens.b.forEach((v,i)=>q.writeInt16LE(v,i*2));f.lens.p.forEach((v,i)=>q.writeFloatLE(v,8+i*4));bufs.push(q)}
  for(const x of f.rects){const q=Buffer.alloc(8);x.forEach((v,i)=>q.writeInt16LE(v,i*2));bufs.push(q)}
  for(const {b,a} of f.ops){nop++;const q=Buffer.alloc(28);b.forEach((v,i)=>q.writeInt16LE(v,i*2));const t=T[a[0]];if(t===undefined)throw Error('unsupported op '+a[0]);q[8]=t;let geo=[0,0,0,0,0],col=[0,0,0],al=1,as=0;
    if(t===0){geo=a.slice(1,6);col=a[6].slice(0,3);al=a[6][3]}else if(t===1){geo=a.slice(1,6);col=a[6];al=a[7]}else if(t===2){as=a[1];geo=[a[2],a[3],0,0,0];col=a[4];al=a[5]}else if(t===5){as=a[1];geo=[a[2],a[3],0,0,0];al=a[4]}else{as=a[1];geo=[a[2],a[3],a[4],0,0];al=a[5]}
    q[9]=Math.round(al*255);col.forEach((v,i)=>q[10+i]=Math.round(v));q.writeUInt16LE(as,14);geo.forEach((v,i)=>q.writeInt16LE(Math.round(v*2),16+i*2));bufs.push(q)}}
  const o=64+r.A.length*12+gi*28;hdr.write(g.name,o,19);hdr.writeUInt32LE(add(Buffer.concat(bufs)),o+20);hdr.writeUInt32LE(g.frames.length,o+24)});
fs.writeFileSync(out+'/trace.bin',Buffer.concat(chunks));
r.refs.forEach(x=>fs.writeFileSync(`${ref}/ref_${x.g}_${x.f}.rgba`,Buffer.from(x.px,'base64')));
console.log('bytes',off,'assets',r.A.length,'ops',nop,'refs',r.refs.length,r.gest.map(g=>g.name+':'+g.frames.length).join(' '));
})();
