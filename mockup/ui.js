/* Launcher: assets, scenes, gestures. */
const FONT='Figtree, "Segoe UI", system-ui, sans-serif';
const WHITE=[255,255,255],INK=[12,16,22],SMOKE=[10,13,20,.42],CLEAR=[255,255,255,.16];
const rgb=(r,g,b)=>[r,g,b];
let masks=new Map(),glyphs={},spr={};
function textMask(s,size,wt){const k=s+'|'+size+'|'+wt;let m=masks.get(k);if(m)return m;
  if(masks.size>500)masks.clear();
  const f=`${wt} ${size}px ${FONT}`,t=mk(8,8);t.font=f;const w=Math.ceil(t.measureText(s).width)+4,h=Math.ceil(size*1.36),c=mk(w,h);
  c.font=f;c.textBaseline='middle';c.fillStyle='#fff';c.fillText(s,2,h/2+size*.04);
  const d=c.getImageData(0,0,w,h).data,a=new Uint8Array(w*h);for(let i=0;i<a.length;i++)a[i]=d[i*4+3];
  m={w,h,a};masks.set(k,m);return m}
function bakeGlyph(ch){const m=textMask(ch,142,600),{w,h,a}=m,n=w*h;let b=Float32Array.from(a);const t=new Float32Array(n),R=4;
  for(let k=0;k<2;k++){for(let y=0;y<h;y++)for(let x=0;x<w;x++){let s=0;for(let i=-R;i<=R;i++)s+=b[y*w+clamp(x+i,0,w-1)];t[y*w+x]=s/9}
    for(let y=0;y<h;y++)for(let x=0;x<w;x++){let s=0;for(let i=-R;i<=R;i++)s+=t[clamp(y+i,0,h-1)*w+x];b[y*w+x]=s/9}}
  const nx=new Float32Array(n),ny=new Float32Array(n);
  for(let y=1;y<h-1;y++)for(let x=1;x<w-1;x++){const i=y*w+x;nx[i]=clamp((b[i-1]-b[i+1])/52,-1,1);ny[i]=clamp((b[i-w]-b[i+w])/52,-1,1)}
  return{ch,w,h,a,nx,ny}}

/* wallpapers: folded light on black, so most of the AMOLED stays dark */
const WALLS=[
  {name:'Ember',base:'#07060a',f:[['#3a0d2b','#8c1c46'],['#e2325a','#ff7a4a'],['#ffb27a','#f2543d'],['#0b4a66','#1ba0b5'],['#08131f','#0d3f5c']]},
  {name:'Lagoon',base:'#03080b',f:[['#06303a','#0a6a72'],['#12b3a6','#a6f0c9'],['#0f7fb5','#1b4fd0'],['#f0a35e','#ef5f6b'],['#07141f','#0b3a52']]},
  {name:'Graphite',base:'#050506',f:[['#1b1d22','#4a4f59'],['#9aa3b0','#e6e9ee'],['#2a2d34','#767d8a'],['#c9502f','#ff9b62'],['#0b0c0f','#24272d']]}];
function bakeWall(w){if(w.bg)return w;const c=mk(W,H);c.fillStyle=w.base;c.fillRect(0,0,W,H);
  const P=[[[-40,60],[120,-60],[250,150],[420,10],[420,250],[230,300],[120,130],[-40,260]],
    [[-40,190],[110,90],[210,300],[420,120],[420,235],[240,390],[120,215],[-40,300]],
    [[-40,262],[110,190],[220,370],[420,212],[420,262],[240,420],[110,270],[-40,330]],
    [[-40,322],[120,250],[200,440],[420,280],[420,390],[250,500],[120,350],[-40,430]],
    [[-40,412],[130,330],[230,500],[420,380],[420,500],[260,520],[120,480],[-40,500]]];
  P.forEach((p,i)=>{const path=()=>{c.beginPath();c.moveTo(...p[0]);c.bezierCurveTo(...p[1],...p[2],...p[3]);c.lineTo(...p[4]);c.bezierCurveTo(...p[5],...p[6],...p[7]);c.closePath()};
    c.save();c.shadowColor='rgba(0,0,0,.75)';c.shadowBlur=34;c.shadowOffsetY=-10;const g=c.createLinearGradient(0,p[0][1],W,p[3][1]+110);g.addColorStop(0,w.f[i][0]);g.addColorStop(1,w.f[i][1]);path();c.fillStyle=g;c.fill();c.restore();
    c.save();path();c.clip();c.lineWidth=2;c.strokeStyle='rgba(255,255,255,.30)';c.stroke();
    for(let k=1;k<7;k++){c.translate(0,7+k);path();c.lineWidth=9;c.strokeStyle=`rgba(255,255,255,${.035-.004*k})`;c.stroke()}c.restore()});
  const g=c.createLinearGradient(0,0,0,H);g.addColorStop(0,'rgba(0,0,0,.45)');g.addColorStop(.4,'rgba(0,0,0,.05)');g.addColorStop(1,'rgba(0,0,0,.3)');c.fillStyle=g;c.fillRect(0,0,W,H);
  w.bg=new Uint32Array(c.getImageData(0,0,W,H).data.buffer);w.fr=boxBlur(w.bg,13,1.3);return w}

/* icons are vector paths baked to RGBA sprites */
const G={ // 24-unit glyphs
  music:c=>{c.stroke(new Path2D('M9 17V6l10-2v11'));for(const [x,y] of [[6.8,17.2],[16.8,15.2]]){c.beginPath();c.ellipse(x,y,2.6,2.1,-.3,0,7);c.fill()}},
  weather:c=>{c.beginPath();c.arc(8.6,8.6,3.4,0,7);c.fill();c.fill(new Path2D('M8 19.5a4 4 0 0 1-.3-8A5.6 5.6 0 0 1 18.200 12.500a3.600 3.600 0 0 1-.2 7Z'))},
  timer:c=>{c.beginPath();c.arc(12,13.2,7.2,0,7);c.stroke();c.stroke(new Path2D('M12 13.200V9M9.500 2.800h5'))},
  activity:c=>c.stroke(new Path2D('M3 12.500h4l3-7.500 4.500 14 2.700-6.500H21')),
  level:c=>{c.beginPath();c.roundRect(2.500,8,19,8,4);c.stroke();c.beginPath();c.arc(12,12,2,0,7);c.fill()},
  voice:c=>{c.beginPath();c.roundRect(8.800,3,6.400,11,3.200);c.fill();c.stroke(new Path2D('M5.500 11.500a6.500 6.500 0 0 0 13 0M12 18v3'))},
  lights:c=>{c.fill(new Path2D('M12 3a6.300 6.300 0 0 0-3.300 11.600V17h6.600v-2.400A6.300 6.300 0 0 0 12 3Z'));c.stroke(new Path2D('M9.800 20.400h4.400'))},
  calendar:c=>{c.beginPath();c.roundRect(4,5,16,15,3.500);c.stroke();c.stroke(new Path2D('M4.500 10h15M8.500 3v3.500M15.500 3v3.500'))},
  dice:c=>{c.stroke(new Path2D('M12 2.8l8 4.600v9.200l-8 4.600-8-4.600V7.400ZM12 7.600l-4.800 7.800h9.600ZM12 2.800v4.800M4 7.400l3.200 8M20 7.400l-3.200 8M4 16.600l3.200-1.200M20 16.600l-3.200-1.200'))},
  settings:c=>{c.stroke(new Path2D('M4 7.500h8M18 7.500h2M4 16.500h2M12 16.500h8'));for(const [x,y] of [[15,7.500],[9,16.500]]){c.beginPath();c.arc(x,y,2.700,0,7);c.stroke()}},
  assistant:c=>{c.stroke(new Path2D('M7.500 4h9a4.200 4.200 0 0 1 4.200 4.200v4.600a4.200 4.200 0 0 1-4.200 4.200h-4.300l-4.200 3.600V17h-.5a4.200 4.200 0 0 1-4.200-4.200V8.200A4.200 4.200 0 0 1 7.500 4ZM8.600 9.800v1.400M12 8.200v4.600M15.400 9.800v1.400'))},
  wifi:c=>{c.stroke(new Path2D('M3.500 9.500a12.500 12.500 0 0 1 17 0M6.800 13.200a7.800 7.800 0 0 1 10.400 0'));c.beginPath();c.arc(12,17.200,1.900,0,7);c.fill()},
  bt:c=>c.stroke(new Path2D('M7 8l10 8-5 4.500v-17L17 8 7 16')),
  bell:c=>{c.fill(new Path2D('M12 3.500a5.800 5.800 0 0 0-5.800 5.800c0 4.500-1.700 6-1.700 7.200h15c0-1.200-1.700-2.700-1.700-7.200A5.800 5.800 0 0 0 12 3.500Z'));c.stroke(new Path2D('M10.300 19.800h3.400'))},
  sun:c=>{c.beginPath();c.arc(12,12,3.800,0,7);c.fill();for(let i=0;i<8;i++){const a=i*Math.PI/4;c.beginPath();c.moveTo(12+Math.cos(a)*6.600,12+Math.sin(a)*6.600);c.lineTo(12+Math.cos(a)*8.600,12+Math.sin(a)*8.600);c.stroke()}},
  vol:c=>{c.fill(new Path2D('M4 9.500h3.500L12 5.500v13L7.500 14.500H4Z'));c.stroke(new Path2D('M15.300 9.200a4.200 4.200 0 0 1 0 5.600M17.900 6.800a7.600 7.600 0 0 1 0 10.400'))},
  play:c=>c.fill(new Path2D('M8 5.200v13.600a.8.8 0 0 0 1.200.7l10.600-6.800a.8.8 0 0 0 0-1.400L9.200 4.500a.8.8 0 0 0-1.200.7Z')),
  pause:c=>{for(const x of [6.500,13.500]){c.beginPath();c.roundRect(x,4.500,4,15,1.500);c.fill()}},
  next:c=>{c.fill(new Path2D('M5 6v12l9.500-6Z'));c.stroke(new Path2D('M18 6.500v11'))},
  prev:c=>{c.fill(new Path2D('M19 6v12l-9.500-6Z'));c.stroke(new Path2D('M6 6.500v11'))}};
const SKY={ // layers of the weather pictures, 24-unit glyphs. Each is one colour, so the board can store them small
  sun:c=>{c.beginPath();c.arc(12,12,4.700,0,7);c.fill();for(let i=0;i<8;i++){const a=i*Math.PI/4;c.beginPath();c.moveTo(12+Math.cos(a)*7.600,12+Math.sin(a)*7.600);c.lineTo(12+Math.cos(a)*9.600,12+Math.sin(a)*9.600);c.stroke()}},
  moon:c=>c.fill(new Path2D('M19.500 14.800A8.200 8.200 0 1 1 10.200 4.300a6.600 6.600 0 0 0 9.300 10.500Z')),
  sunb:c=>{c.beginPath();c.arc(8.600,8.600,3.700,0,7);c.fill();for(let i=2;i<7;i++){const a=(i+1)*Math.PI/4+.1;c.beginPath();c.moveTo(8.600+Math.cos(a)*5.800,8.600+Math.sin(a)*5.800);c.lineTo(8.600+Math.cos(a)*7,8.600+Math.sin(a)*7);c.stroke()}},
  moonb:c=>c.fill(new Path2D('M13 9.800A5 5 0 1 1 8 3a4.200 4.200 0 0 0 5 6.800Z')),
  cloud:c=>c.fill(new Path2D('M8 19.500a4 4 0 0 1-.3-8A5.600 5.600 0 0 1 18.200 12.500a3.600 3.600 0 0 1-.2 7Z')),
  rain:c=>c.stroke(new Path2D('M8.500 18.300l-1 2.800M12.700 18.300l-1 2.800M16.900 18.300l-1 2.800')),
  snow:c=>{for(const [x,y] of [[8.300,18.400],[12.600,18.400],[16.900,18.400],[10.400,21.200],[14.700,21.200]]){c.beginPath();c.arc(x,y,1.050,0,7);c.fill()}},
  bolt:c=>c.fill(new Path2D('M13.400 15.600l-4.200 4.500h2.900l-1.200 3.300 4.700-4.900h-3l1.700-2.900Z')),
  fog:c=>c.stroke(new Path2D('M5 9h11M8 13h12M4.500 17h13'))};
const APPS=[['music','Music','#ff5470','#c81e4e'],['weather','Weather','#4db8ff','#1668d6'],['timer','Timer','#ffb14a','#ee6a1f'],
  ['activity','Activity','#4fe0a8','#0c9a78'],['lights','Lights','#ffd95e','#f0a114'],['voice','Recorder','#ff8b6b','#d9402f'],
  ['calendar','Calendar','#f6f7f9','#ccd3dc'],['level','Level','#46d5d8','#0c8796'],['settings','Settings','#8b95a5','#4a5361'],['assistant','Assistant','#7f9dff','#3c44dc'],['dice','Dice','#b78cff','#5a2fcf']]
  .map(([id,name,a,b])=>({id,name,a,b,tint:[...[1,3,5].map(i=>parseInt(b.slice(i,i+2),16)*.22+6|0),.66]}));
function sprite(id,w,h,f){const c=mk(w,h);f(c);spr[id]={id,w,h,d:c.getImageData(0,0,w,h).data}}
function bakeIcons(){
  const pen=(c,k,col)=>{c.fillStyle=c.strokeStyle=col;c.lineWidth=2;c.lineCap=c.lineJoin='round';G[k](c)};
  for(const a of APPS)sprite(a.id,112,112,c=>{const g=c.createLinearGradient(20,0,80,112);g.addColorStop(0,a.a);g.addColorStop(1,a.b);
    c.beginPath();c.roundRect(1,1,110,110,36);c.fillStyle=g;c.fill();c.save();c.clip();
    const s=c.createRadialGradient(40,-20,10,40,-20,110);s.addColorStop(0,'rgba(255,255,255,.5)');s.addColorStop(1,'rgba(255,255,255,0)');c.fillStyle=s;c.fillRect(0,0,112,112);
    c.lineWidth=4;const e=c.createLinearGradient(0,0,112,112);e.addColorStop(0,'rgba(255,255,255,.85)');e.addColorStop(.45,'rgba(255,255,255,.08)');e.addColorStop(1,'rgba(255,255,255,.4)');c.strokeStyle=e;c.beginPath();c.roundRect(1,1,110,110,36);c.stroke();c.restore();
    c.translate(24,24);c.scale(64/24,64/24);pen(c,a.id,a.id==='calendar'?'#d23c3c':a.id==='lights'?'#5a3500':'#fff')});
  for(const k in G)for(const [s,col] of [['w','#fff'],['k','#10151c']])sprite(k+'-'+s,72,72,c=>{c.scale(3,3);pen(c,k,col)});
  for(const k in SKY)for(const w of [72,96])sprite('sky-'+k+w,w,w,c=>{c.scale(w/24,w/24);c.fillStyle=c.strokeStyle='#fff';c.lineWidth=1.700;c.lineCap=c.lineJoin='round';SKY[k](c)});
  for(const w of [72,96])sprite('fair'+w,w,w,c=>{c.scale(w/24,w/24);c.lineWidth=1.700;c.lineCap='round';c.fillStyle=c.strokeStyle='#ffc85a';SKY.sunb(c);c.fillStyle='#fff';SKY.cloud(c)});
  sprite('art',160,160,c=>{c.beginPath();c.roundRect(0,0,160,160,30);c.clip();c.fillStyle='#0d3f5c';c.fillRect(0,0,160,160);
    [['#ff7a4a',118,48,60],['#ffd08a',118,48,34],['#e2325a',30,150,74],['#1ba0b5',120,170,58]].forEach(([f,x,y,r])=>{c.fillStyle=f;c.beginPath();c.arc(x,y,r,0,7);c.fill()})})}

/* ---------- state ---------- */
const calm=matchMedia('(prefers-reduced-motion: reduce)').matches;
const spring=(x,k=260,c=25)=>({x,v:0,t:x,k,c:calm?2*Math.sqrt(k):c,held:false});
const S={sheet:spring(0,230,23),ctl:spring(0,250,24),card:spring(1,300,29),app:spring(0,210,25),lens:spring(0,420,24),bubx:spring(0,90,9),buby:spring(0,90,9)};
const press=APPS.map(()=>spring(1,520,20)),tog={wifi:spring(1,300,24),bt:spring(0,300,24),bell:spring(1,300,24)};
const st={app:null,wall:0,bri:.8,vol:.55,play:true,song:74,timerEnd:0,timerLeft:272,timerOn:false,lamps:[1,0,1,0],lampS:[1,0,1,0].map(v=>spring(v,300,24)),rec:false,tilt:[0,0],reveal:null,batt:78};
const all=()=>[...Object.values(S),...press,...Object.values(tog),...st.lampS];
function step(dt){for(const s of all()){if(s.held)continue;let n=Math.max(1,Math.ceil(dt/.004)),h=dt/n;
    while(n--){s.v+=(-s.k*(s.x-s.t)-s.c*s.v)*h;s.x+=s.v*h}
    if(Math.abs(s.x-s.t)<.0006&&Math.abs(s.v)<.006){s.x=s.t;s.v=0}}}
const wall={apply(i){const w=bakeWall(WALLS[i]);bg.set(w.bg);fr.set(w.fr);extra.push([0,0,W,H])},
  reveal(i,x,y){st.reveal={w:bakeWall(WALLS[i]),x,y,r:0};st.wall=i},
  step(dt){const v=st.reveal;if(!v)return;const r0=v.r,r1=v.r=v.r+dt*(calm?4000:620),T=[46,56];
    for(let ty=0;ty<H;ty+=T[1])for(let tx=0;tx<W;tx+=T[0]){const nx=clamp(v.x,tx,tx+T[0])-v.x,ny=clamp(v.y,ty,ty+T[1])-v.y,near=Math.hypot(nx,ny),far=Math.hypot(Math.max(v.x-tx,tx+T[0]-v.x),Math.max(v.y-ty,ty+T[1]-v.y));
      if(near>r1||far<r0)continue;extra.push([tx-32,ty-32,tx+T[0]+32,ty+T[1]+32]);/* rims bend light by up to 30 px */
      for(let y=ty;y<ty+T[1];y++)for(let x=tx;x<tx+T[0];x++)if((x-v.x)**2+(y-v.y)**2<=r1*r1){const i=y*W+x;bg[i]=v.w.bg[i];fr[i]=v.w.fr[i]}}
    if(r1>Math.hypot(W,H)){bg.set(v.w.bg);fr.set(v.w.fr);st.reveal=null}}};

/* ---------- scenes ---------- */
let hitList=[];
const hit=(x,y,w,h,o)=>hitList.push({x:x+grp.x,y:y+grp.y,w,h,...o});
function within(g,f){const o=grp;grp={a:g.a??o.a,x:o.x+(g.x||0),y:o.y+(g.y||0),clip:g.clip||o.clip};f();grp=o}
const p2=n=>String(n).padStart(2,'0'),mmss=s=>Math.floor(s/60)+':'+p2(Math.floor(s%60)),DAY=['Sunday','Monday','Tuesday','Wednesday','Thursday','Friday','Saturday'],MON=['January','February','March','April','May','June','July','August','September','October','November','December'];
const timeLeft=()=>st.timerOn?Math.max(0,(st.timerEnd-clock)/1000):st.timerLeft;
const RINGS=[[.82,rgb(255,84,112)],[.64,rgb(79,224,168)],[.91,rgb(77,184,255)]];
const CARDS=[
  ()=>{D.text('c0a','Design review',24,34,26,600);D.text('c0b','14:30 to 15:15, Studio 2',24,66,21,500,WHITE,.78);D.text('c0c','Tomorrow',24,94,21,600,rgb(255,196,140))},
  ()=>{D.sprite('c1i',spr.fair72,58,57,72);D.text('c1t','18°',104,46,50,600);D.text('c1d','Light wind',104,86,21,500,WHITE,.8);D.text('c1h','H 21',312,42,21,600,WHITE,1,2);D.text('c1l','L 12',312,72,21,500,WHITE,.7,2)},
  ()=>{D.sprite('c2i',spr.art,60,57,80);D.text('c2t','Night Ferry',114,36,25,600);D.text('c2a','Ona Vale',114,64,21,500,WHITE,.75);D.rr('c2b',116,86,196,6,3,WHITE,.25);D.rr('c2p',116,86,196*st.song/212,6,3,WHITE,.95)},
  ()=>{RINGS.forEach(([f,c],i)=>{D.arc('c3b'+i,60,57,36-i*12,4.5,1,c,.22);D.arc('c3r'+i,60,57,36-i*12,4.5,f,c)});D.text('c3a','6,540 steps',116,40,25,600);D.text('c3c','82% of today’s goal',116,72,21,500,WHITE,.78)}];
const ICON=74,CX=[76,184,292],SLOT=[4,2,3,5,6,7,8,9,10,1,0]; // place of each app in the sheet; the first three are on the home screen
const SHEET=p=>({x:mix(14,8,p),y:mix(338,8,p),w:mix(340,352,p),h:mix(100,432,p),r:50});
const iconPos=(i,p)=>[CX[SLOT[i]%3],mix(388,56,p)+(SLOT[i]/3|0)*mix(138,104,p)],iconSize=p=>mix(ICON,64,clamp(p,0,1));

function home(now){const p=clamp(S.sheet.x,0,1.2),d=new Date(now),k=clamp(S.ctl.x,0,1),fade=1-ramp(p,.05,.32);
  const T=p2(d.getHours())+p2(d.getMinutes());let w=0;const g=[T[0],T[1],':',T[2],T[3]].map(c=>glyphs[c]),gap=-7;g.forEach(q=>w+=q.w+gap);let x=(W-w+gap)/2;
  within({a:fade},()=>{g.forEach((q,i)=>{D.glyph('dg'+i,q,x,8);x+=q.w+gap});
    D.text('date',DAY[d.getDay()]+', '+d.getDate()+' '+MON[d.getMonth()],W/2,182,23,600,WHITE,.92,1)});
  // card carousel: only this strip changes while paging
  within({a:1-ramp(p,.2,.6)},()=>{if(grp.a>0)CARDS.forEach((f,i)=>{const o=(i-S.card.x)*352;if(Math.abs(o)<360){const X=16+o;D.glass('card'+i,X,204,336,114,38,SMOKE);within({x:Math.round(X),y:204},f)}});
    CARDS.forEach((_,i)=>{const n=1-clamp(Math.abs(i-S.card.x),0,1);D.rr('dot'+i,W/2-34+i*18-(n*5),325,8+n*10,7,3.5,WHITE,.35+.6*n)})});
  const s=SHEET(p);D.glass('sheet',s.x,s.y,s.w,s.h,s.r,SMOKE);hit(s.x,s.y,s.w,s.h,{});
  within({clip:[s.x+6,s.y+4,s.x+s.w-6,s.y+s.h-4]},()=>APPS.forEach((a,i)=>{const row=SLOT[i]/3|0,al=row?ramp(p,.25+row*.1,.6+row*.12):1;if(al<=0)return;
    let [ix,iy]=iconPos(i,p);iy+=(1-al)*26;const hide=st.app===i&&S.app.x>.02;
    if(!hide)D.sprite('ic'+i,spr[a.id],ix,iy,iconSize(p)*press[i].x*(row?mix(.8,1,al):1),al);
    D.text('il'+i,a.name,ix,iy+mix(56,46,p),20,600,WHITE,ramp(p,.55,.95)*al,1);
    hit(ix-54,iy-(p>.5?38:46),108,p>.5?100:92,{icon:i,tap:()=>openApp(i)})}));
  if(k>0||S.ctl.x>0)controls(clamp(S.ctl.x,0,1.15))}

function slider(id,ic,y,v,set){D.rr(id+'t',28,y,300,62,31,WHITE,.14);D.rr(id+'f',28,y,62+238*v,62,31,WHITE,.92);D.sprite(id+'i',spr[ic+'-k'],59,y+31,34);
  const gx=grp.x;hit(28,y-4,300,70,{drag:x=>set(clamp((x-gx-28-6-31)/238,0,1))})}
function controls(p){const y=mix(-326,8,p);D.glass('ctl',8,y,352,320,54,SMOKE);hit(8,y,352,320,{});
  within({x:6,y:Math.round(y)},()=>{
    [['wifi','Wi-Fi',108],['bell','Sounds',248]].forEach(([k,n,x])=>{const t=clamp(tog[k].x,0,1.1),r=36+3*Math.sin(Math.PI*clamp(t,0,1));
      D.rr('tb'+k,x-r,62-r,r*2,r*2,r,WHITE,.14+.78*clamp(t,0,1));D.sprite('ti'+k,spr[k+(t>.5?'-k':'-w')],x,62,38);D.text('tl'+k,n,x,118,20,600,WHITE,.9,1);
      hit(x-60,14,120,116,{tap:()=>tog[k].t=tog[k].t?0:1})});
    slider('br','sun',142,st.bri,v=>st.bri=v);slider('vo','vol',214,st.vol,v=>st.vol=v);
    D.text('bat',st.batt+'% battery, about 9 hours',178,296,20,600,WHITE,.8,1)})}

const VIEW={
  dice(){D.text('d0','The dice run on the board.',W/2,216,22,500,WHITE,.85,1)},
  music(){D.sprite('mA',spr.art,W/2,150,144);D.text('mt','Night Ferry',W/2,246,30,700,WHITE,1,1);D.text('ma','Ona Vale',W/2,280,22,500,WHITE,.75,1);
    D.rr('mb',44,308,280,8,4,WHITE,.22);D.rr('mp',44,308,280*st.song/212,8,4,WHITE);hit(30,292,308,40,{drag:x=>st.song=clamp((x-44)/280,0,1)*212});
    D.sprite('m0',spr['prev-w'],92,370,44);D.rr('mc',148,334,72,72,36,WHITE,.95);D.sprite('m1',spr[st.play?'pause-k':'play-k'],184,370,38);D.sprite('m2',spr['next-w'],276,370,44);
    hit(140,326,88,88,{tap:()=>st.play=!st.play});hit(50,330,84,80,{tap:()=>st.song=0});hit(234,330,84,80,{tap:()=>st.song=0})},
  weather(){D.text('wt','18°',34,128,104,600);D.sprite('wi',spr.fair96,290,118,96);D.text('wl','H 21  L 12',290,184,21,500,WHITE,.85,1);D.text('wd','Partly cloudy',36,194,23,600);D.text('wp','Lisbon, °C',36,223,21,500,WHITE,.75);
    [[15,18],[16,19],[17,21],[18,20],[19,17],[20,15]].forEach(([h,t],i)=>{const x=48+i*54,l=26+58*(t-15)/6;D.rr('wb'+i,x-9,366-l,18,l,9,i===2?rgb(255,196,120):rgb(120,200,255),.95);D.text('wv'+i,t+'°',x+2,348-l,20,600,WHITE,1,1);D.text('wh'+i,p2(h),x,388,20,500,WHITE,.7,1)})},
  timer(){const l=timeLeft();D.arc('tr',W/2,216,112,8,1,WHITE,.14);D.arc('tf',W/2,216,112,8,l/300,rgb(255,177,74));D.text('tt',mmss(Math.ceil(l)),W/2,212,68,600,WHITE,1,1);
    D.text('ts',st.timerOn?'Tap to pause':l>0?'Tap to start':'Done, tap to reset',W/2,372,22,600,WHITE,.85,1);
    hit(40,90,288,310,{tap(){if(timeLeft()<=0){st.timerOn=false;st.timerLeft=300}else if(st.timerOn){st.timerLeft=timeLeft();st.timerOn=false}else{st.timerEnd=clock+st.timerLeft*1000;st.timerOn=true}}})},
  activity(){const e=1-(1-ramp(S.app.x,.55,1))**3;RINGS.forEach(([f,c],i)=>{D.arc('ab'+i,W/2,182,98-i*27,11,1,c,.2);D.arc('ar'+i,W/2,182,98-i*27,11,f*e,c)});
    [['Move','412'],['Stand','7 h'],['Steps','6,540']].forEach(([n,v],i)=>{const x=CX[i];D.text('av'+i,v,x,330,28,700,RINGS[i][1],1,1);D.text('an'+i,n,x,362,21,500,WHITE,.78,1)})},
  lights(){['Desk','Shelf','Hall','Porch'].forEach((n,i)=>{const x=24+(i%2)*164,y=84+(i>>1)*156,t=clamp(st.lampS[i].x,0,1);
    D.rr('lb'+i,x,y,156,146,36,rgb(255,mix(255,214,t),mix(255,110,t)),mix(.12,.95,t));D.sprite('li'+i,spr[t>.5?'lights-k':'lights-w'],x+42,y+44,46);D.text('ln'+i,n,x+22,y+94,24,600,t>.5?INK:WHITE);D.text('ls'+i,t>.5?'On':'Off',x+22,y+121,20,500,t>.5?INK:WHITE,.75);
    hit(x,y,156,146,{tap(){st.lamps[i]^=1;st.lampS[i].t=st.lamps[i]}})})},
  voice(now){const t=now/1000;for(let i=0;i<17;i++){const h=st.rec?18+Math.abs(Math.sin(t*5.1+i*.9)*Math.sin(t*2.3+i*.37))*120:14;D.rr('vb'+i,40+i*17,190-h/2,10,h,5,i%4===1?rgb(255,139,107):WHITE,.95)}
    D.rr('vc',142,304,84,84,42,rgb(232,66,50));D.rr('vi',st.rec?169:164,st.rec?331:326,st.rec?30:40,st.rec?30:40,st.rec?8:20,WHITE);hit(130,292,108,108,{tap:()=>st.rec=!st.rec});D.text('vt',st.rec?'Listening':'Tap to record',W/2,276,22,600,WHITE,.85,1)},
  calendar(now){const d=new Date(now),y=d.getFullYear(),m=d.getMonth(),f=(new Date(y,m,1).getDay()+6)%7,n=new Date(y,m+1,0).getDate();D.text('cm',MON[m],30,100,30,700);
    [...'MTWTFSS'].forEach((c,i)=>D.text('cw'+i,c,46+i*46,136,20,600,WHITE,.55,1));
    for(let i=1;i<=n;i++){const c=(f+i-1)%7,r=(f+i-1)/7|0,X=46+c*46,Yy=172+r*(f+n>35?41:47),t=i===d.getDate();if(t)D.rr('cd',X-19,Yy-19,38,38,19,rgb(232,66,50));D.text('cn'+i,''+i,X,Yy,22,t?700:500,WHITE,c>4&&!t?.65:1,1)}},
  level(){D.arc('v0',W/2,216,126,2,1,WHITE,.35);D.arc('v1',W/2,216,46,1.5,1,WHITE,.7);const x=S.bubx.x*86,y=S.buby.x*86;D.glass('bub',W/2+x-40,216+y-40,80,80,40,[150,250,235,.6]);
    const a=Math.round(Math.hypot(...st.tilt)*30);D.text('vd',a?a+'°':'Level',W/2,376,30,700,a?WHITE:rgb(120,240,200),1,1)},
  assistant(){D.text('q1','Ask me anything',W/2,160,30,700,WHITE,1,1);D.text('q2','Tap, then just speak. Answers',W/2,206,21,500,WHITE,.8,1);D.text('q3','come from your own voice server.',W/2,234,21,500,WHITE,.8,1);
    D.text('q4','Tap to ask',W/2,330,20,600,WHITE,.85,1);D.rr('qb',150,348,68,68,34,WHITE,.95);D.sprite('qm',spr['voice-k'],184,382,38)},
  settings(){D.text('s0','Wallpaper',30,104,24,600);WALLS.forEach((w,i)=>{const x=28+i*106,s=thumb(i);D.sprite('sw'+i,s,x+50,184,100);if(st.wall===i)D.rr('ss'+i,x+36,256,28,7,3.5,WHITE);hit(x,120,100,150,{tap:(X,Y)=>{if(st.wall!==i)wall.reveal(i,X,Y)}})});
    slider('sb','sun',300,st.bri,v=>st.bri=v);D.text('sl','Brightness',W/2,384,20,600,WHITE,.8,1)}};
function thumb(i){const id='th'+i;if(!spr[id]){const w=bakeWall(WALLS[i]),c=mk(W,H),im=c.createImageData(W,H);new Uint32Array(im.data.buffer).set(w.bg);c.putImageData(im,0,0);sprite(id,100,122,k=>{k.beginPath();k.roundRect(0,0,100,122,24);k.clip();k.drawImage(c.canvas,0,0,100,122)})}return spr[id]}
function appView(now){if(st.app===null)return;const p=S.app.x;if(p<=.004&&S.app.t===0&&!S.app.held){st.app=null;return}
  const a=APPS[st.app],e=clamp(p,0,1),[ix,iy]=iconPos(st.app,clamp(S.sheet.x,0,1)),z=iconSize(S.sheet.x),x=mix(ix-z/2,0,e),y=mix(iy-z/2,0,e),w=mix(z,W,e),h=mix(z,H,e);
  D.glass('app',x,y,w,h,24+Math.round(e*8)*4,a.tint);hitList=[];hit(0,0,W,H,{});
  const k=ramp(e,.0,.9);D.sprite('appi',spr[a.id],mix(ix,52,k),mix(iy,44,k),mix(z,40,k));
  within({a:ramp(e,.6,.96),y:(1-e)*70,clip:[x+3,y+3,x+w-3,y+h-3]},()=>{D.text('appn',a.name,84,44,24,600);D.text('appt',p2(new Date(now).getHours())+':'+p2(new Date(now).getMinutes()),334,44,22,600,WHITE,.85,2);
    if(a.id!=='level'||e>.97)VIEW[a.id](now);D.rr('bar',136,432,96,6,3,WHITE,.7)})}
function openApp(i){st.app=i;S.app.t=1;S.app.x=Math.max(S.app.x,0)}

/* ---------- gestures ---------- */
const F={down:false};
function velocity(){const h=F.hist,b=h[h.length-1];let a=h[0];for(const q of h)if(b.t-q.t<=90){a=q;break}const dt=Math.max(.012,(b.t-a.t)/1000);return[(b.x-a.x)/dt,(b.y-a.y)/dt]}
function grab(s){s.held=true;s.v=0;F.s=s;F.s0=s.x}
function touchDown(x,y,t){if(F.down)return;Object.assign(F,{down:true,x,y,x0:x,y0:y,t0:t,mode:null,s:null,hist:[{x,y,t}],hot:null,long:false});
  for(let i=hitList.length-1;i>=0;i--){const h=hitList[i];if(x>=h.x&&x<h.x+h.w&&y>=h.y&&y<h.y+h.h){F.hot=h;break}}
  if(F.hot?.icon!==undefined)press[F.hot.icon].t=.86;
  if(!F.hot?.drag)S.lens.t=1}
function touchMove(x,y,t){if(!F.down)return;F.x=x;F.y=y;F.hist.push({x,y,t});if(F.hist.length>12)F.hist.shift();const dx=x-F.x0,dy=y-F.y0;
  if(F.mode==='drag'){F.hot.drag(x);return}
  if(!F.mode&&Math.hypot(dx,dy)>10){press.forEach(s=>s.t=1);const v=Math.abs(dy)>Math.abs(dx);F.mode='none';
    if(F.hot?.drag&&!v){F.mode='drag';F.hot.drag(x);return} // sideways moves the slider, up or down still swipes
    if(st.app!==null){if(v&&dy<0&&F.y0>300||!v&&dx>0&&F.x0<56){F.mode=v?'home':'back';grab(S.app)}}
    else if(S.ctl.t>.5){if(v&&dy<0){F.mode='ctl';grab(S.ctl)}}
    else if(S.sheet.t>.5){if(v&&dy>0){F.mode='sheet';grab(S.sheet)}}
    else if(v){F.mode=dy<0?'sheet':'ctl';grab(dy<0?S.sheet:S.ctl)}else{F.mode='card';grab(S.card)}
    F.gx=x;F.gy=y}
  const s=F.s;if(!s)return;const ex=x-F.gx,ey=y-F.gy,rub=v=>v<0?v*.25:v>1?1+(v-1)*.25:v;
  if(F.mode==='sheet')s.x=rub(F.s0-ey/316);
  else if(F.mode==='ctl')s.x=rub(F.s0+ey/320);
  else if(F.mode==='card'){let v=F.s0-ex/352;s.x=v<0?v*.3:v>3?3+(v-3)*.3:v}
  else if(F.mode==='home')s.x=clamp(F.s0+ey/380,.12,1);
  else if(F.mode==='back')s.x=clamp(F.s0-ex/420,.12,1)}
function touchUp(){if(!F.down)return;F.down=false;S.lens.t=0;press.forEach(s=>s.t=1);const [vx,vy]=velocity(),s=F.s;
  if(!F.mode){if(!F.long){if(F.hot?.drag)F.hot.drag(F.x);else if(F.hot?.tap)F.hot.tap(F.x,F.y);else if(!F.hot&&S.ctl.t>.5)S.ctl.t=0}return}
  if(!s)return;s.held=false;
  if(F.mode==='sheet'){s.v=-vy/316;s.t=s.x+s.v*.18>.5?1:0}
  if(F.mode==='ctl'){s.v=vy/320;s.t=s.x+s.v*.18>.5?1:0}
  if(F.mode==='card'){s.v=-vx/352;const o=Math.round(F.s0);s.t=clamp(Math.round(s.x+s.v*.16),Math.max(0,o-1),Math.min(3,o+1))}
  if(F.mode==='home'){s.v=vy/380;s.t=s.x+s.v*.2<.72?0:1}
  if(F.mode==='back'){s.v=-vx/420;s.t=s.x+s.v*.2<.78?0:1}}
function longPress(t){if(F.down&&!F.mode&&!F.long&&t-F.t0>520&&!F.hot&&st.app===null&&S.ctl.t<.5&&S.sheet.t<.5){F.long=true;wall.reveal((st.wall+1)%WALLS.length,F.x,F.y)}}

/* one simulated frame: advance, build the display list, redraw what changed */
let lx=0,ly=0,lastSec=0,clock=0;
function frame(dt,now,wallNow,partial){
  clock=now;step(dt);wall.step(dt);longPress(now);
  S.bubx.t=-st.tilt[0];S.buby.t=-st.tilt[1];
  const a=-.53+st.tilt[0]*1.1,b=-.85+st.tilt[1]*1.1,l=Math.hypot(a,b)||1;light.x=Math.round(a/l*25)/25;light.y=Math.round(b/l*25)/25;
  if(st.play){lastSec+=dt;if(lastSec>=1){st.song=(st.song+Math.floor(lastSec))%212;lastSec%=1}}
  L=[];hitList=[];home(wallNow);appView(wallNow);
  const k=clamp(S.lens.x,0,1.15);lens=null;
  if(k>.03){if(F.down){lx=F.x;ly=F.y}const [vx,vy]=F.down&&F.hist.length>2?velocity():[0,0],R=58*k,rx=R*(1+clamp(Math.abs(vx)/5000-Math.abs(vy)/9000,-.12,.22)),ry=R*(1+clamp(Math.abs(vy)/5000-Math.abs(vx)/9000,-.12,.22));
    const bb=[Math.max(0,Math.floor(lx-rx-1)),Math.max(0,Math.floor(ly-ry-1)),Math.min(W,Math.ceil(lx+rx+1)),Math.min(H,Math.ceil(ly+ry+1))];
    if(bb[2]>bb[0]&&bb[3]>bb[1]){const p=[half(lx),half(ly),half(rx),half(ry),q2(clamp(k,0,1))];lens={b:bb,p,key:p.join()+bb+light.x+light.y}}}
  return renderFrame(partial)}
function boot(){masks.clear();glyphs={};for(const c of '0123456789:')glyphs[c]=bakeGlyph(c);bakeIcons();prev=new Map();wall.apply(st.wall)}
