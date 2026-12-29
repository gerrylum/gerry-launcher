/* Glass launcher renderer: plain software drawing into a 368x448 buffer, the way
   firmware would do it. No canvas filters or compositing are used at run time. */
const W=368,H=448,BEZ=16;
const fb=new Uint32Array(W*H);            // composed frame
const bg=new Uint32Array(W*H);            // wallpaper (PSRAM)
const fr=new Uint32Array(W*H);            // blurred wallpaper (PSRAM), baked once
const cost={copy:0,glass:0,rim:0,mask:0,fill:0,lens:0};
// CPU cycles per pixel on one ESP32-S3 core, fitted to the V2 board's slowest frames in the fourth benchmark build.
const CYC={copy:4,glass:6,rim:42,mask:24,fill:7,lens:90},CORES=1.6; // two cores draw 1.6 times as fast as one
const clamp=(v,a,b)=>v<a?a:v>b?b:v, mix=(a,b,t)=>a+(b-a)*t, ramp=(t,a,b)=>clamp((t-a)/(b-a),0,1);
const light={x:-.53,y:-.85};

/* ---------- baking (once per wallpaper) ---------- */
function boxBlur(src,rad,sat){
  const n=W*H,out=new Uint32Array(n),ch=[0,1,2].map(c=>Float32Array.from(src,p=>p>>>(c*8)&255)),tmp=new Float32Array(n);
  for(const a of ch)for(let k=0;k<3;k++)for(const [cnt,len,st,ln] of [[H,W,1,W],[W,H,W,1]]){
    for(let j=0;j<cnt;j++){const o=j*ln;let s=0;
      for(let i=-rad;i<=rad;i++)s+=a[o+clamp(i,0,len-1)*st];
      for(let i=0;i<len;i++){tmp[o+i*st]=s/(2*rad+1);s+=a[o+Math.min(i+rad+1,len-1)*st]-a[o+Math.max(i-rad,0)*st]}}
    a.set(tmp)}
  for(let i=0;i<n;i++){const r=ch[0][i],g=ch[1][i],b=ch[2][i],l=.3*r+.59*g+.11*b,f=v=>clamp(l+(v-l)*sat,0,255)|0;
    out[i]=f(r)|f(g)<<8|f(b)<<16|0xff000000}
  return out}
const mk=(w,h)=>{const c=document.createElement('canvas');c.width=w;c.height=h;return c.getContext('2d',{willReadFrequently:true})};

/* ---------- drawing primitives, all clipped to c=[x0,y0,x1,y1) ---------- */
function blend(i,r,g,b,a){const p=fb[i],q=1-a;fb[i]=(p&255)*q+r*a|((p>>>8&255)*q+g*a)<<8|((p>>>16&255)*q+b*a)<<16|0xff000000}
function drawBg(c){for(let y=c[1];y<c[3];y++){const o=y*W;fb.set(bg.subarray(o+c[0],o+c[2]),o+c[0])}cost.copy+=(c[2]-c[0])*(c[3]-c[1])}

/* Glass slab. The inside only depends on screen position, so a moving slab
   needs its edges redrawn and nothing else. */
function drawGlass(c,x,y,w,h,r,t){
  const hw=w/2,hh=h/2,mx=x+hw,my=y+hh;r=Math.min(r,hw,hh);const B=Math.min(BEZ,r),ix=hw-r,iy=hh-r;
  const [tr,tg,tb,ta]=t,q=1-ta,ar=tr*ta,ag=tg*ta,ab=tb*ta,Lx=light.x,Ly=light.y;let nG=0,nR=0;
  for(let py=c[1];py<c[3];py++){const dy=py+.5-my,ay=Math.abs(dy)-iy,o=py*W;
    for(let px=c[0];px<c[2];px++){const dx=px+.5-mx,ax=Math.abs(dx)-ix;let d,nx=0,ny=0;
      if(ax>0&&ay>0){const l=Math.sqrt(ax*ax+ay*ay);d=r-l;nx=(dx<0?-ax:ax)/l;ny=(dy<0?-ay:ay)/l}
      else if(ax>ay){d=r-ax;nx=dx<0?-1:1}else{d=r-ay;ny=dy<0?-1:1}
      if(d<=-.5)continue;
      const i=o+px;
      if(d>=B){const p=fr[i];fb[i]=(p&255)*q+ar|((p>>>8&255)*q+ag)<<8|((p>>>16&255)*q+ab)<<16|0xff000000;nG++;continue}
      nR++;
      const e=1-Math.max(d,0)/B,k=30*e*e,sx=clamp(px-nx*k|0,0,W-1),sy=clamp(py-ny*k|0,0,H-1),j=sy*W+sx,f=fr[j],s=bg[j],m=e*.75;
      const ld=nx*Lx+ny*Ly,sp=(d<2.2?(ld>0?ld*ld*.85:ld*ld*.42)*(1-Math.abs(d-.8)/1.6):0),gl=Math.min(1,e*e*e*.13*(1+ld)+Math.max(0,sp));
      const v=q+(1-q)*e*.35,u=1-v;
      let R=((f&255)*(1-m)+(s&255)*m)*v+tr*u,G=((f>>>8&255)*(1-m)+(s>>>8&255)*m)*v+tg*u,Bl=((f>>>16&255)*(1-m)+(s>>>16&255)*m)*v+tb*u;
      R+=(255-R)*gl;G+=(255-G)*gl;Bl+=(255-Bl)*gl;
      if(d<.5)blend(i,R,G,Bl,d+.5);else fb[i]=R|G<<8|Bl<<16|0xff000000}}
  cost.glass+=nG;cost.rim+=nR}

function drawRR(c,x,y,w,h,r,col,a){
  const hw=w/2,hh=h/2,mx=x+hw,my=y+hh;r=Math.min(r,hw,hh);const ix=hw-r,iy=hh-r;let n=0;
  for(let py=c[1];py<c[3];py++){const ay=Math.abs(py+.5-my)-iy,o=py*W;for(let px=c[0];px<c[2];px++){
    const ax=Math.abs(px+.5-mx)-ix,d=ax>0&&ay>0?r-Math.sqrt(ax*ax+ay*ay):r-Math.max(ax,ay);
    if(d>-.5){n++;blend(o+px,col[0],col[1],col[2],d<.5?(d+.5)*a:a)}}}
  cost.fill+=n}

function drawArc(c,cx,cy,R,th,f,col,a){ // ring from 12 o'clock, f = 0..1, round caps
  const end=f*Math.PI*2,ex=Math.sin(end)*R,ey=-Math.cos(end)*R;let n=0;
  for(let py=c[1];py<c[3];py++)for(let px=c[0];px<c[2];px++){const x=px+.5-cx,y=py+.5-cy,l=Math.sqrt(x*x+y*y);
    if(Math.abs(l-R)>th+1)continue;
    let g=Math.atan2(x,-y);if(g<0)g+=Math.PI*2;
    const d=g<=end||f>=1?th-Math.abs(l-R):th-Math.sqrt(Math.min(x*x+(y+R)*(y+R),(x-ex)*(x-ex)+(y-ey)*(y-ey)));
    if(d>-.5){n++;blend(py*W+px,col[0],col[1],col[2],clamp(d+.5,0,1)*a)}}
  cost.fill+=n}

function drawMask(c,m,x,y,col,a){let n=0;
  for(let py=c[1];py<c[3];py++){let j=(py-y)*m.w+c[0]-x;for(let px=c[0];px<c[2];px++,j++){const v=m.a[j];if(v){n++;blend(py*W+px,col[0],col[1],col[2],v/255*a)}}}
  cost.mask+=n}

function drawSprite(c,s,x,y,w,a){const k=s.w/w;let n=0; // bilinear, RGBA
  for(let py=c[1];py<c[3];py++)for(let px=c[0];px<c[2];px++){
    const u=clamp((px+.5-x)*k-.5,0,s.w-1.01),v=clamp((py+.5-y)*k-.5,0,s.h-1.01),ui=u|0,vi=v|0,fu=u-ui,fv=v-vi,o=(vi*s.w+ui)*4,p=o+s.w*4,D=s.d;
    const w0=(1-fu)*(1-fv),w1=fu*(1-fv),w2=(1-fu)*fv,w3=fu*fv,S=z=>D[o+z]*w0+D[o+4+z]*w1+D[p+z]*w2+D[p+4+z]*w3;
    const al=S(3)/255;if(al>.004){n++;blend(py*W+px,S(0),S(1),S(2),al*a)}}
  cost.mask+=n*1.6}

function drawGlassGlyph(c,g,x,y,a){let n=0;const Lx=light.x,Ly=light.y;
  for(let py=c[1];py<c[3];py++){let j=(py-y)*g.w+c[0]-x;for(let px=c[0];px<c[2];px++,j++){const v=g.a[j];if(!v)continue;n++;
    const nx=g.nx[j],ny=g.ny[j],i=clamp(py-ny*26|0,0,H-1)*W+clamp(px-nx*26|0,0,W-1),p=bg[i],ld=nx*Lx+ny*Ly,s=clamp(ld>0?ld*1.2:-ld*.2,0,1);
    const t=.68+s*.32,sh=ld<0?1+ld*.2:1,z=ch=>((p>>>ch&255)*(1-t)+255*t)*sh;
    blend(py*W+px,z(0),z(8),z(16),v/255*a)}}
  cost.rim+=n}

/* Liquid lens under the finger: magnifies what has already been drawn. */
function drawLens(b,cx,cy,rx,ry,a){const bw=b[2]-b[0],bh=b[3]-b[1],cp=new Uint32Array(bw*bh);let n=0;
  for(let y=0;y<bh;y++)cp.set(fb.subarray((y+b[1])*W+b[0],(y+b[1])*W+b[2]),y*bw);
  for(let y=0;y<bh;y++)for(let x=0;x<bw;x++){const dx=(x+b[0]+.5-cx)/rx,dy=(y+b[1]+.5-cy)/ry,q=dx*dx+dy*dy;if(q>=1.03)continue;n++;
    const l=Math.sqrt(q),e=Math.max(0,l-.7)/.3,k=l<.7?.84+.06*q:mix(.87,.42,e*e),sx=clamp(cx+dx*rx*k-b[0]|0,0,bw-1),sy=clamp(cy+dy*ry*k-b[1]|0,0,bh-1),p=cp[sy*bw+sx];
    const ld=(dx*light.x+dy*light.y)/(l||1),g=clamp(e*e*e*(ld>0?.75*ld*ld:.35*ld*ld)+.04+e*.07,0,1),cov=clamp((1-l)*rx+.5,0,1)*a;
    blend((y+b[1])*W+x+b[0],mix(p&255,255,g),mix(p>>>8&255,255,g),mix(p>>>16&255,255,g),cov)}
  cost.lens+=n}

/* ---------- display list and dirty rectangles ---------- */
let L=[],prev=new Map(),grp={a:1,x:0,y:0,clip:null},extra=[];
function push(id,x0,y0,x1,y1,hash,draw,o){
  let b=[Math.max(0,Math.floor(x0)),Math.max(0,Math.floor(y0)),Math.min(W,Math.ceil(x1)),Math.min(H,Math.ceil(y1))];
  const k=grp.clip;if(k)b=[Math.max(b[0],Math.ceil(k[0])),Math.max(b[1],Math.ceil(k[1])),Math.min(b[2],Math.floor(k[2])),Math.min(b[3],Math.floor(k[3]))];
  if(b[2]<=b[0]||b[3]<=b[1])return;
  L.push({id,b,hash,draw,...o})}
const q2=v=>Math.round(v*50)/50, half=v=>Math.round(v*2)/2;
const D={
  glass(id,x,y,w,h,r,t){w=Math.round(x+w);h=Math.round(y+h);x=Math.round(x);y=Math.round(y);w-=x;h-=y;r=Math.round(r);/* whole pixels: corner lighting can be cached */if(w<4||h<4)return;
    push(id,x-1,y-1,x+w+1,y+h+1,t.join(),c=>drawGlass(c,x,y,w,h,r,t),{g:[x,y,w,h,r],lh:light.x+'|'+light.y})},
  rr(id,x,y,w,h,r,col,a=1){x=half(x+grp.x);y=half(y+grp.y);w=half(w);h=half(h);a=q2(a*grp.a);if(a<=0||w<=0)return;
    push(id,x-1,y-1,x+w+1,y+h+1,[x,y,w,h,r,col,a].join(),c=>drawRR(c,x,y,w,h,r,col,a))},
  arc(id,cx,cy,R,th,f,col,a=1){cx+=grp.x;cy=half(cy+grp.y);a=q2(a*grp.a);if(a<=0)return;const e=R+th+1;
    push(id,cx-e,cy-e,cx+e,cy+e,[cx,cy,R,th,f.toFixed(4),col,a].join(),c=>drawArc(c,cx,cy,R,th,f,col,a))},
  text(id,s,x,y,size,wt=500,col=[255,255,255],a=1,al=0){a=q2(a*grp.a);if(a<=0)return;const m=textMask(s,size,wt);
    x=Math.round(x+grp.x-m.w*al/2);y=Math.round(y+grp.y-m.h/2);
    push(id,x,y,x+m.w,y+m.h,[s,x,y,size,wt,col,a].join(),c=>drawMask(c,m,x,y,col,a))},
  sprite(id,s,cx,cy,w,a=1){cx=Math.round(cx+grp.x);cy=Math.round(cy+grp.y);w=Math.round(w/2)*2;/* even sizes are pre-scaled on the board */a=q2(a*grp.a);if(a<=0||w<2)return;const h=w*s.h/s.w,x=cx-w/2,y=cy-h/2;
    push(id,x,y,x+w,y+h,[s.id,x,y,w,a].join(),c=>drawSprite(c,s,x,y,w,a))},
  glyph(id,g,x,y,a=1){a=q2(a*grp.a);x=Math.round(x+grp.x);y=Math.round(y+grp.y);if(a<=0)return;
    push(id,x,y,x+g.w,y+g.h,[g.ch,x,y,a,light.x,light.y].join(),c=>drawGlassGlyph(c,g,x,y,a))}
};
const area=r=>(r[2]-r[0])*(r[3]-r[1]), uni=(a,b)=>[Math.min(a[0],b[0]),Math.min(a[1],b[1]),Math.max(a[2],b[2]),Math.max(a[3],b[3])];
const hits=(a,b)=>a[0]<b[2]&&b[0]<a[2]&&a[1]<b[3]&&b[1]<a[3], inside=(a,b)=>a[0]>=b[0]&&a[1]>=b[1]&&a[2]<=b[2]&&a[3]<=b[3];
const band=r=>{const B=Math.min(BEZ,r);return Math.ceil(Math.max(B,r-(r-B)*.7071))+2};
function rimRects(p,c){const [ax,ay,aw,ah,ar]=p,[x,y,w,h,r]=c,k=Math.max(band(ar),band(r));
  const x0=Math.min(ax,x)-1,x1=Math.max(ax+aw,x+w)+1,y0=Math.min(ay,y)-1,y1=Math.max(ay+ah,y+h)+1;
  const l=Math.max(ax,x)+k,R=Math.min(ax+aw,x+w)-k,t=Math.max(ay,y)+k,b=Math.min(ay+ah,y+h)-k;
  if(l>=R||t>=b)return[[x0,y0,x1,y1]];
  return[[x0,y0,x1,t],[x0,b,x1,y1],[x0,t,l,b],[R,t,x1,b]]}
let lens=null,lastLens=null;
function renderFrame(partial){
  for(const k in cost)cost[k]=0;
  let d=extra;extra=[];const cur=new Map();
  for(const it of L){cur.set(it.id,it);const p=prev.get(it.id);
    if(!p)d.push(it.b);
    else if(it.g&&p.g&&p.hash===it.hash){if(p.g.join()!==it.g.join()||p.lh!==it.lh)d.push(...rimRects(p.g,it.g))}
    else if(p.hash!==it.hash||p.b.join()!==it.b.join())d.push(p.b,it.b)}
  for(const [id,p] of prev)if(!cur.has(id))d.push(p.b);
  prev=cur;
  // the lens reads finished pixels, so its whole box is redrawn whenever it moves or something under it changes
  const lb=lens&&lens.b,same=lens&&lastLens&&lens.key===lastLens.key;
  if(lastLens&&!same)d.push(lastLens.b);if(lb&&!same)d.push(lb);
  if(!partial&&d.length)d=[[0,0,W,H]];
  // even-aligned windows: a hard requirement of the panel controller
  d=d.map(r=>[Math.max(0,Math.floor(r[0]))&~1,Math.max(0,Math.floor(r[1]))&~1,Math.min(W,Math.ceil(r[2])+1&~1),Math.min(H,Math.ceil(r[3])+1&~1)]).filter(r=>r[2]>r[0]&&r[3]>r[1]);
  const lr=lb&&lb.map((v,i)=>i<2?v&~1:v+1&~1);let whole=!lb||!same;
  for(let again=true;again;){again=false;if(!whole&&d.some(r=>hits(r,lr))){d.push(lr);whole=true} // re-checked after every merge
    for(let i=0;i<d.length&&!again;i++)for(let j=i+1;j<d.length;j++){const u=uni(d[i],d[j]);
    if(area(u)<=area(d[i])+area(d[j])+700){d[i]=u;d.splice(j,1);again=true;break}}}
  let px=0;
  for(const r of d){px+=area(r);let s=-1;
    for(let i=L.length-1;i>=0;i--){const g=L[i].g;if(g){const k=band(g[4]);if(inside(r,[g[0]+k,g[1]+k,g[0]+g[2]-k,g[1]+g[3]-k])&&inside(r,L[i].b)){s=i;break}}}
    if(s<0)drawBg(r);
    for(let i=Math.max(0,s);i<L.length;i++){const b=L[i].b;if(hits(b,r))L[i].draw([Math.max(b[0],r[0]),Math.max(b[1],r[1]),Math.min(b[2],r[2]),Math.min(b[3],r[3])])}}
  if(lb&&d.some(r=>hits(r,lb)))drawLens(lb,...lens.p);
  lastLens=lens;
  let cyc=0;for(const k in CYC)cyc+=cost[k]*CYC[k];
  return{rects:d,px,cpu:cyc/240e3/CORES}} // ms at 240 MHz
