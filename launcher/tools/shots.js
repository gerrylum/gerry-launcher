// Plays script.txt in the mockup and saves its pictures, for tools/test.c to compare with.
// Usage: node shots.js <url of the mockup> <script> <out dir>
const {chromium}=require(process.env.PLAYWRIGHT||'playwright');const fs=require('fs');const [,,url,script,out]=process.argv;
(async()=>{const b=await chromium.launch();const p=await b.newPage({viewport:{width:1200,height:1000}});p.on('pageerror',e=>console.log('ERR',e.message));
await p.goto(url);await p.waitForTimeout(3000);await p.evaluate(()=>{self.requestAnimationFrame=()=>0});
const r=await p.evaluate(lines=>{let t=1e6;const wall=new Date(2026,11,28,21,8).getTime(),shots={};clock=t;let at=[0,0];
 const b64=u=>{let o='';for(let i=0;i<u.length;i+=32768)o+=String.fromCharCode.apply(null,u.subarray(i,i+32768));return btoa(o)};
 Object.values(S).forEach(s=>{s.x=s.t;s.v=0;s.held=false});lastSec=0;st.song=74;
 const f=()=>{t+=1000/60;frame(1/60,t,wall,true)};
 for(const l of lines){const [c,...a]=l.split(' '),n=a.map(Number);
  if(c==='F')for(let i=0;i<n[0];i++)f();
  if(c==='D'){at=n;touchDown(n[0],n[1],t)}
  if(c==='M'){const k=Math.round(n[2]/16.7),[x,y]=at;for(let i=1;i<=k;i++){touchMove(x+(n[0]-x)*i/k,y+(n[1]-y)*i/k,t);f()}at=n}
  if(c==='U')touchUp();if(c==='T')openApp(n[0]);if(c==='L')st.tilt=n;
  if(c==='S')shots[a[0]]=b64(new Uint8Array(fb.buffer))}
 return shots},fs.readFileSync(script,'utf8').split('\n').filter(l=>l&&l[0]!=='#'));
await b.close();for(const k in r)fs.writeFileSync(`${out}/${k}.rgba`,Buffer.from(r[k],'base64'));console.log(Object.keys(r).length,'shots')})();
