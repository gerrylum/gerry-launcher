// Draws the pictures of the game and packs them into trader.bin and pictures.h. Usage: node tools/bake.js   (needs playwright and the internet, for the font)
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright'), fs = require('fs'), path = require('path');
const HERE = path.join(__dirname, '..');
/* ---------- noise on a ball, so that nothing has a seam ---------- */
const P = new Uint8Array(512); { let s = 7; const r = () => (s = s * 16807 % 2147483647) / 2147483647, a = [...Array(256).keys()]; for (let i = 255; i > 0; i--) { const j = r() * (i + 1) | 0; [a[i], a[j]] = [a[j], a[i]]; } for (let i = 0; i < 512; i++) P[i] = a[i & 255]; }
const mix = (a, b, t) => a + (b - a) * t, clamp = (v, a = 0, b = 1) => v < a ? a : v > b ? b : v, smooth = (a, b, x) => { x = clamp((x - a) / (b - a)); return x * x * (3 - 2 * x); };
const noise = (x, y, z) => { const X = Math.floor(x), Y = Math.floor(y), Z = Math.floor(z), f = v => v * v * v * (v * (v * 6 - 15) + 10), u = x - X, v = y - Y, w = z - Z, a = f(u), b = f(v), c = f(w);
  const g = (i, j, k) => { const h = P[P[P[X + i & 255] + (Y + j & 255)] + (Z + k & 255)] & 15, q = u - i, r = v - j, s = w - k, m = h < 8 ? q : r, n = h < 4 ? r : h === 12 || h === 14 ? q : s; return (h & 1 ? -m : m) + (h & 2 ? -n : n); };
  return mix(mix(mix(g(0, 0, 0), g(1, 0, 0), a), mix(g(0, 1, 0), g(1, 1, 0), a), b), mix(mix(g(0, 0, 1), g(1, 0, 1), a), mix(g(0, 1, 1), g(1, 1, 1), a), b), c); };
const fbm = (x, y, z, o = 5) => { let s = 0, a = .5; for (let i = 0; i < o; i++) { s += a * noise(x, y, z); x = x * 2.03 + 11; y = y * 2.03 + 5; z = z * 2.03 + 3; a *= .5; } return s; };
const ridge = (x, y, z, o = 5) => { let s = 0, a = .5; for (let i = 0; i < o; i++) { s += a * (1 - Math.abs(noise(x, y, z)) * 2); x = x * 2.1 + 7; y = y * 2.1; z = z * 2.1 + 9; a *= .5; } return s; };
const hex = s => [1, 3, 5].map(i => parseInt(s.substr(i, 2), 16)), ramp = (t, ...c) => { t = clamp(t) * (c.length - 1); const i = Math.min(c.length - 2, t | 0), a = hex(c[i]), b = hex(c[i + 1]); return a.map((v, k) => mix(v, b[k], t - i)); };
const over = (a, b, t) => a.map((v, k) => mix(v, b[k], t));
/* craters: for each, a place on the ball and a size */
const craters = (n, seed, most) => { let s = seed; const r = () => (s = s * 16807 % 2147483647) / 2147483647; return [...Array(n)].map(() => { const z = r() * 2 - 1, a = r() * 6.283, q = Math.sqrt(1 - z * z); return [q * Math.cos(a), q * Math.sin(a), z, most * (.15 + .85 * r() ** 3)]; }); };
const dents = (C, x, y, z) => { let h = 0; for (const [a, b, c, R] of C) { const d = Math.acos(clamp(x * a + y * b + z * c, -1, 1)) / R; if (d < 1.5) h += d < 1 ? -.5 + .9 * d ** 4 : .4 * (1 - (d - 1) * 2) ** 2; } return h; };
const C1 = craters(60, 99, .36), C2 = craters(40, 5, .2);
/* each world: position on the ball -> [colour, own light] */
const WORLDS = [
  (x, y, z) => { const h = fbm(x * 1.7 + 3, y * 1.7, z * 1.7) + .03, c = smooth(.06, .3, fbm(x * 2.6 + 9, y * 4 + fbm(x * 3, y * 3, z * 3) * 2, z * 2.6)); let k = h < 0 ? ramp(1 + h * 5, '#06255c', '#0b4a8f', '#1f8fb8') : ramp(h * 4.2, '#d8cf8a', '#5fae4a', '#2c7f3c', '#7a8a4c', '#a99c74'); if (Math.abs(y) > .83) k = over(k, [235, 245, 250], smooth(.83, .9, Math.abs(y) + h * .2)); return [over(k, [250, 252, 255], c * .9)]; },
  (x, y, z) => { const c = ridge(x * 2.1, y * 2.1, z * 2.1), h = fbm(x * 4, y * 4, z * 4), l = smooth(.66, .82, c + h * .12); return [over(ramp(.5 + h * 1.2, '#1b1110', '#3c2420', '#6b3d30', '#8d5a45'), [255, 120, 30], l), ramp(l, '#000000', '#a01c02', '#ff6a10', '#ffd060')]; },
  (x, y, z) => { const h = fbm(x * 2, y * 2, z * 2), c = ridge(x * 1.6 + 5, y * 1.6, z * 1.6, 6); return [over(ramp(.5 + h * 1.1, '#6fa9cf', '#b7dcef', '#eaf6fc', '#ffffff'), hex('#2c6a9c'), smooth(.74, .9, c) * .8)]; },
  (x, y, z) => { const h = fbm(x * 2.2 + 1, y * 2.2, z * 2.2), sea = smooth(.0, -.06, h), g = Math.max(smooth(.74, .9, ridge(x * 5, y * 5, z * 5, 3)), smooth(.1, .32, noise(x * 26, y * 26, z * 26)) * .9), d = smooth(-.1, .2, fbm(x * 3 + 4, y * 3, z * 3) + .05), l = g * d * (1 - sea); return [over(ramp(.5 + h, '#3b4560', '#66738f', '#98a3b8'), hex('#16284a'), sea), ramp(l, '#000000', '#7a4a18', '#ffc468', '#fff2cc')]; },
  (x, y, z) => { const w = fbm(x * 2, y * 2, z * 2), h = fbm(x * 1.6 + w, y * 6 + w * 2, z * 1.6), d = Math.sin((y * 46 + w * 26)) * .05; return [over(ramp(.5 + h * 1.3 + d, '#7c3f1c', '#b96a30', '#e2a457', '#f4d08c'), hex('#5a2c18'), smooth(.1, .3, -dents(C2, x, y, z)) * .5)]; },
  (x, y, z) => { const h = fbm(x * 2.1 + 6, y * 2.1, z * 2.1), v = smooth(.76, .9, ridge(x * 3.4, y * 3.4, z * 3.4, 4)), sea = smooth(-.02, -.1, h), s = smooth(.3, .5, noise(x * 19, y * 19, z * 19)); return [over(ramp(.45 + h * 1.5, '#4a1550', '#8a2a78', '#d4569c', '#f59ac0'), hex('#1b1246'), sea), ramp(Math.max(v, s) * (1 - sea * .7), '#000000', '#0a6a72', '#38e0c8', '#c8fff0')]; },
  (x, y, z) => { const w = fbm(x * 2.4, y * 5, z * 2.4), b = noise(3, y * 7 + w * .9, 1) + noise(9, y * 17 + w * 1.6, 4) * .5, t = Math.hypot((Math.atan2(z, x) - .6) * 1.1, (y + .32) * 3.6), k = ramp(.5 + b * .9, '#8a5a3c', '#c88f5c', '#e8c48c', '#f6e6c4', '#d9a06a'); return [over(k, hex('#b8482a'), smooth(.55, .2, t) * .85)]; },
  (x, y, z) => { const h = fbm(x * 3.2, y * 3.2, z * 3.2), d = dents(C1, x, y, z), s = smooth(.44, .5, noise(x * 30, y * 30, z * 30)) * smooth(.0, .15, fbm(x * 2, y * 2 + 7, z * 2)); return [ramp(.48 + h * .7 + d * .62, '#1c1826', '#4b4460', '#857c9c', '#bdb4d0'), ramp(s, '#000000', '#7a3cff', '#e8b8ff')]; },
];
const TW = 320, TH = 160, all = [], head = []; let size = 0;
const add = (buf, al = 4) => { while (size % al) { all.push(Buffer.alloc(1)); size++; } const at = size; all.push(buf); size += buf.length; return at; };
/* 256 colours out of six numbers, colour and own light together: cut the boxes at the widest side */
const reduce = px => { const n = px.length / 6; let boxes = [[...Array(n).keys()].filter(i => i % 2 === 0)]; const weigh = [1, 1.2, .8, .9, .9, .7];
  while (boxes.length < 256) { let best = -1, bs = 0, ax = 0; boxes.forEach((b, i) => { for (let k = 0; k < 6; k++) { let lo = 1e9, hi = -1; for (const q of b) { const v = px[q * 6 + k]; if (v < lo) lo = v; if (v > hi) hi = v; } const s = (hi - lo) * weigh[k] * Math.sqrt(Math.sqrt(b.length)); if (b.length > 1 && s > bs) { bs = s; best = i; ax = k; } } }); if (best < 0) break; const b = boxes[best].sort((i, j) => px[i * 6 + ax] - px[j * 6 + ax]), h = b.length >> 1; boxes[best] = b.slice(0, h); boxes.push(b.slice(h)); }
  const pal = boxes.map(b => [0, 1, 2, 3, 4, 5].map(k => b.reduce((s, q) => s + px[q * 6 + k], 0) / b.length)), out = Buffer.alloc(n), seen = new Map();
  for (let i = 0; i < n; i++) { const c = [0, 1, 2, 3, 4, 5].map(k => px[i * 6 + k]), key = c.map(v => v >> 1).join(); let m = seen.get(key); if (m === undefined) { let bd = 1e9; pal.forEach((p, j) => { let d = 0; for (let k = 0; k < 6; k++) d += ((p[k] - c[k]) * weigh[k]) ** 2; if (d < bd) { bd = d; m = j; } }); seen.set(key, m); } out[i] = m; }
  return { pal, out }; };
WORLDS.forEach((f, w) => { const px = new Float32Array(TW * TH * 6);
  for (let j = 0; j < TH; j++) for (let i = 0; i < TW; i++) { const la = ((j + .5) / TH - .5) * Math.PI, lo = (i + .5) / TW * Math.PI * 2, c = Math.cos(la), [a, e = [0, 0, 0]] = f(c * Math.cos(lo), Math.sin(la), c * Math.sin(lo)); px.set([...a, ...e], (j * TW + i) * 6); }
  const { pal, out } = reduce(px), p = Buffer.alloc(256 * 8); pal.forEach((c, i) => { for (let k = 0; k < 3; k++) { p[i * 8 + k] = clamp(c[k], 0, 255); p[i * 8 + 4 + k] = clamp(c[3 + k], 0, 255); } });
  const at = add(p, 16); add(out); if (!w) head.push(`#define AT_WORLDS ${at}`); });
/* ---------- rocks: two of them, turning. Each pixel has 5 bits of light and 3 of cover ---------- */
const RW = 64, TURNS = 12;
{ const o = Buffer.alloc(2 * TURNS * RW * RW); let q = 0; const C = craters(14, 3, .5), L = [-.55, -.6, .58];
  for (let k = 0; k < 2; k++) { const R = (x, y, z) => .74 + .42 * fbm(x * 1.1 + k * 9, y * 1.1, z * 1.1, 3) + .07 * dents(C, x, y, z);
    for (let t = 0; t < TURNS; t++) { const a = t / TURNS * 6.2832, ca = Math.cos(a), sa = Math.sin(a), b = .5, cb = Math.cos(b), sb = Math.sin(b);
      const own = (x, y, z) => { const y1 = y * cb - z * sb, z1 = y * sb + z * cb; return [x * ca + z1 * sa, y1, -x * sa + z1 * ca]; }, into = (x, y, z) => { const l = Math.hypot(x, y, z) || 1e-6, n = own(x / l, y / l, z / l); return l - R(...n); };
      for (let j = 0; j < RW; j++) for (let i = 0; i < RW; i++) { let cover = 0, light = 0; for (const [u, v] of [[.25, .25], [.75, .25], [.25, .75], [.75, .75]]) { const x = (i + u) / RW * 2 - 1, y = (j + v) / RW * 2 - 1; let z = 1, hit = false; for (let n = 0; n < 46 && z > -.6; n++) { const d = into(x, y, z); if (d < .012) { hit = true; break; } z -= Math.max(d * .55, .012); } if (!hit) continue;
          const e = .03, g = [into(x + e, y, z) - into(x - e, y, z), into(x, y + e, z) - into(x, y - e, z), into(x, y, z + e) - into(x, y, z - e)], m = Math.hypot(...g), d = Math.max(0, (g[0] * L[0] + g[1] * L[1] + g[2] * L[2]) / m), nn = own(x, y, z), rim = Math.max(0, g[0] / m * .8 + g[1] / m * .5) ** 2 * .22; cover++; light += .05 + d * (.72 + .5 * fbm(nn[0] * 5, nn[1] * 5, nn[2] * 5, 3)) + rim; }
        o[q++] = clamp(Math.round(cover ? light / cover * 31 : 0), 0, 31) << 3 | Math.round(cover / 4 * 7); } } }
  head.push(`#define AT_ROCKS ${add(o, 16)}`); }
/* ---------- the cloud of dust behind everything ---------- */
{ const W = 47, H = 57, o = Buffer.alloc(W * H); for (let j = 0; j < H; j++) for (let i = 0; i < W; i++) { const x = i / 14, y = j / 14, w = fbm(x + 3, y, 2, 4); o[j * W + i] = clamp(smooth(-.12, .55, fbm(x * .8 + w * 2, y * .8 + w, 5, 5) + .12 - Math.abs(x - y * .7 - .2) * .09)) * 255; } head.push(`#define DUST_W ${W}\n#define DUST_H ${H}\n#define AT_DUST ${add(o)}`); }
/* ---------- goods and signs, drawn with the browser, and the font ---------- */
const page = () => {
  const cv = (w, h = w) => { const c = document.createElement('canvas'); c.width = w; c.height = h; return c; };
  const lin = (x, x0, y0, x1, y1, ...c) => { const g = x.createLinearGradient(x0, y0, x1, y1); c.forEach((k, i) => g.addColorStop(i / (c.length - 1), k)); return g; };
  const rad = (x, cx, cy, r, ...c) => { const g = x.createRadialGradient(cx, cy, 0, cx, cy, r); c.forEach((k, i) => g.addColorStop(i / (c.length - 1), k)); return g; };
  const fill = (x, f, p) => { x.fillStyle = f; x.fill(p); }, P = s => new Path2D(s);
  const box = (x, X, Y, a, b, h, top, left, right) => { fill(x, top, P(`M${X} ${Y}l${a} ${-a / 2}l${b} ${b / 2}l${-a} ${a / 2}z`)); fill(x, left, P(`M${X} ${Y}l${b} ${b / 2}v${h}l${-b} ${-b / 2}z`)); fill(x, right, P(`M${X + b} ${Y + b / 2}l${a} ${-a / 2}v${h}l${-a} ${a / 2}z`)); };
  const GOODS = [
    x => { const d = P('M50 6C62 28 82 44 82 64A32 32 0 0 1 18 64C18 44 38 28 50 6Z'); fill(x, rad(x, 40, 52, 56, '#c9f4ff', '#4fbcf2', '#1766c0', '#0b3f8c'), d); x.save(); x.clip(d); fill(x, 'rgba(255,255,255,.16)', P('M10 66C30 54 44 78 62 68S84 60 96 66V110H0Z')); x.restore(); fill(x, 'rgba(255,255,255,.85)', P('M31 56C31 48 37 42 41 36C42 46 37 52 37 62C37 70 31 66 31 56Z')); },
    x => { fill(x, lin(x, 0, 20, 0, 96, '#8fe070', '#2f8f3c'), P('M52 30C50 14 64 4 82 8C82 22 70 32 52 30Z')); x.strokeStyle = '#7a4a24'; x.lineWidth = 5; x.lineCap = 'round'; x.stroke(P('M50 38C50 26 46 18 40 12')); fill(x, rad(x, 36, 46, 60, '#ffb08a', '#f2553c', '#c0202c', '#7c1020'), P('M50 36C60 26 88 30 88 58C88 80 70 96 60 94C54 92 46 92 40 94C30 96 12 80 12 58C12 30 40 26 50 36Z')); fill(x, 'rgba(255,255,255,.6)', P('M24 54C24 44 30 39 36 38C34 46 30 52 29 62C26 62 24 58 24 54Z')); },
    x => { const bar = (X, Y) => { fill(x, lin(x, X, Y - 20, X + 50, Y, '#fff3c4', '#e8b04a'), P(`M${X + 8} ${Y}l20 -14h22l-8 14z`)); fill(x, lin(x, X, Y, X, Y + 22, '#f0b850', '#a8641c'), P(`M${X + 8} ${Y}h34l6 22h-46z`)); fill(x, '#7c4410', P(`M${X + 42} ${Y}l8 -14l8 20l-10 16z`)); }; bar(4, 70); bar(40, 70); bar(22, 42); },
    x => { x.save(); x.translate(50, 50); x.rotate(-.7); const c = P('M-42 -2A20 20 0 0 1 -22 -22H22A20 20 0 0 1 22 18H-22A20 20 0 0 1 -42 -2Z'); x.save(); x.clip(c); x.fillStyle = lin(x, 0, -22, 0, 18, '#ffffff', '#e8eef6', '#98a8c0'); x.fillRect(-50, -30, 50, 60); x.fillStyle = lin(x, 0, -22, 0, 18, '#ff9ac4', '#f0407c', '#9c1450'); x.fillRect(0, -30, 50, 60); x.restore(); fill(x, 'rgba(255,255,255,.75)', P('M-26 -16H24A3 3 0 0 1 24 -10H-26A3 3 0 0 1 -26 -16Z')); x.restore(); },
    x => { x.fillStyle = '#d8b45c'; for (let i = 0; i < 5; i++) { const k = 24 + i * 11; x.fillRect(k, 6, 6, 88); x.fillRect(6, k, 88, 6); } x.beginPath(); x.roundRect(15, 15, 70, 70, 9); x.fillStyle = lin(x, 15, 15, 85, 85, '#3f7c74', '#1c4a4a', '#0e2c30'); x.fill(); x.beginPath(); x.roundRect(31, 31, 38, 38, 5); x.fillStyle = lin(x, 31, 31, 69, 69, '#9ff5d8', '#35b894', '#14705c'); x.fill(); fill(x, 'rgba(255,255,255,.5)', P('M36 36H56L36 56Z')); },
    x => { fill(x, rad(x, 50, 50, 50, 'rgba(190,120,255,.75)', 'rgba(150,80,255,.25)', 'rgba(120,60,255,0)'), P('M0 0H100V100H0Z')); fill(x, '#f4dcff', P('M50 6L70 34L50 46L30 34Z')); fill(x, '#b070f0', P('M30 34L50 46V94L26 62Z')); fill(x, '#7c3cc8', P('M70 34L50 46V94L74 62Z')); fill(x, '#d8a8ff', P('M50 6L30 34L26 62L20 40Z')); fill(x, '#5c24a0', P('M50 6L70 34L74 62L80 40Z')); fill(x, 'rgba(255,255,255,.9)', P('M50 12L62 32L50 40Z')); },
  ];
  const line = (x, p, w = 7) => { x.strokeStyle = '#fff'; x.lineWidth = w; x.lineCap = x.lineJoin = 'round'; x.stroke(P(p)); };
  const SIGNS = { // one colour
    TRADE: x => { line(x, 'M14 34H80M62 16L80 34L62 52M86 68H20M38 50L20 68L38 86'); },
    SHIP: x => { fill(x, '#fff', P('M50 6C60 20 64 36 64 52L88 74V84L62 78L58 90H42L38 78L12 84V74L36 52C36 36 40 20 50 6Z')); x.globalCompositeOperation = 'destination-out'; fill(x, '#fff', P('M50 30A7 11 0 1 1 49.9 30Z')); },
    MAP: x => { x.beginPath(); x.arc(50, 50, 22, 0, 7); x.fillStyle = '#fff'; x.fill(); x.save(); x.translate(50, 50); x.rotate(-.45); x.lineWidth = 7; x.strokeStyle = '#fff'; x.beginPath(); x.ellipse(0, 0, 43, 14, 0, -.55, Math.PI + .55); x.stroke(); x.restore(); },
    PARTS: x => { line(x, 'M26 78L56 46', 15); x.beginPath(); x.arc(66, 34, 22, 0, 7); x.fillStyle = '#fff'; x.fill(); x.globalCompositeOperation = 'destination-out'; x.save(); x.translate(66, 34); x.rotate(-.785); x.fillRect(-1, -8, 40, 16); x.restore(); },
    DICE: x => { x.save(); x.translate(50, 50); x.rotate(-.2); x.beginPath(); x.roundRect(-34, -34, 68, 68, 15); x.fillStyle = '#fff'; x.fill(); x.globalCompositeOperation = 'destination-out'; for (const [a, b] of [[-17, -17], [17, -17], [0, 0], [-17, 17], [17, 17]]) { x.beginPath(); x.arc(a, b, 7, 0, 7); x.fill(); } x.restore(); },
    CRATE: x => { fill(x, '#fff', P('M50 10L86 28L50 46L14 28ZM12 36L46 53V92L12 74ZM88 36L54 53V92L88 74Z')); },
    BACK: x => line(x, 'M62 18L30 50L62 82', 10),
    NEXT: x => line(x, 'M38 18L70 50L38 82', 10),
    UP: x => fill(x, '#fff', P('M50 20L86 76H14Z')), DOWN: x => fill(x, '#fff', P('M50 80L86 24H14Z')),
  };
  const draw = (f, w) => { const c = cv(w * 4), x = c.getContext('2d'); x.scale(w / 25, w / 25); f(x); let s = c; while (s.width > w) { const d = cv(s.width / 2); d.getContext('2d').drawImage(s, 0, 0, d.width, d.width); s = d; } return { w, d: [...s.getContext('2d').getImageData(0, 0, w, w).data] }; };
  const FONT = '"Chakra Petch"', all = [...Array(95)].map((_, i) => String.fromCharCode(32 + i)), big = [...new Set(' 0123456789,-+Star Freight')], mid = all.filter(c => /[A-Za-z0-9 ,!?'.-]/.test(c)), t = cv(8).getContext('2d');
  const fonts = [[21, 600, 0], [25, 600, 0], [34, 700, 2], [52, 700, 1]].map(([size, wt, few]) => { const set = [all, big, mid][few], f = `${wt} ${size}px ${FONT}`; t.font = f; const h = Math.ceil(size * 1.36), adv = c => t.measureText(c).width;
    const G = set.map(c => { const w = Math.ceil(adv(c)) + 7, ph = [0, .5].map(x => { const k = cv(w, h).getContext('2d'); k.font = f; k.textBaseline = 'middle'; k.fillStyle = '#fff'; k.fillText(c, 3 + x, h / 2 + size * .04); return [...k.getImageData(0, 0, w, h).data].filter((_, i) => i % 4 === 3); }); let y0 = h, y1 = 0; for (const a of ph) a.forEach((v, i) => { if (v) { const y = i / w | 0; y0 = Math.min(y0, y); y1 = Math.max(y1, y + 1); } }); if (y1 <= y0) y0 = y1 = 0; return { c: c.charCodeAt(0), w, y0, h: y1 - y0, adv: adv(c), d: ph.map(a => a.slice(y0 * w, y1 * w)) }; });
    const kern = []; for (const x of set) for (const y of set) { const k = t.measureText(x + y).width - adv(x) - adv(y); if (Math.abs(k) > .04) kern.push([x.charCodeAt(0), y.charCodeAt(0), Math.round(k * 32)]); } return { size, h, G, kern }; });
  return { fonts, goods: [32, 56, 84].map(w => GOODS.map(f => draw(f, w))), signs: Object.entries(SIGNS).map(([k, f]) => [k, draw(f, k === 'UP' || k === 'DOWN' ? 16 : k === 'BACK' || k === 'NEXT' ? 28 : 40)]) };
};
(async () => {
  const b = await chromium.launch(process.env.HTTPS_PROXY ? { proxy: { server: process.env.HTTPS_PROXY } } : {}), p = await b.newPage({ ignoreHTTPSErrors: false }); p.on('pageerror', e => { throw e; });
  const ttf = {}; for (const w of [600, 700]) { const css = await (await fetch(`https://fonts.googleapis.com/css2?family=Chakra+Petch:wght@${w}`)).text(); ttf[w] = Buffer.from(await (await fetch(css.match(/url\((.*?)\)/)[1])).arrayBuffer()).toString('base64'); }
  await p.setContent(`<style>${[600, 700].map(w => `@font-face{font-family:"Chakra Petch";font-weight:${w};src:url(data:font/ttf;base64,${ttf[w]})}`).join('')}</style>`);
  await p.evaluate(() => Promise.all([600, 700].map(w => document.fonts.load(w + ' 30px "Chakra Petch"'))));
  const r = await p.evaluate(page); await b.close();
  const at = add(Buffer.alloc(0), 16); head.push(`#define GOOD_SIZES 3\nstatic const uint8_t GOOD_W[GOOD_SIZES] = { ${r.goods.map(g => g[0].w)} };\n#define AT_GOODS ${at}`);
  for (const set of r.goods) for (const g of set) { const n = g.w * g.w, o = Buffer.alloc(n * 3); for (let i = 0; i < n; i++) { const c = (k, s) => Math.min(255, g.d[i * 4 + k] + (4 >> s)); o.writeUInt16LE((c(0, 0) >> 3) << 11 | (c(1, 1) >> 2) << 5 | c(2, 0) >> 3, i * 2); o[n * 2 + i] = g.d[i * 4 + 3]; } add(o); }
  head.push(`enum { ${r.signs.map(([k]) => 'SIGN_' + k)}, SIGNS };\nstatic const struct { uint8_t w; uint32_t at; } SIGN[SIGNS] = { ${r.signs.map(([, g]) => `{ ${g.w}, ${add(Buffer.from(g.d.filter((_, i) => i % 4 === 3)))} }`)} };`);
  const rows = r.fonts.map(f => { const gt = Buffer.alloc(f.G.length * 16); f.G.forEach((g, i) => { const q = i * 16; gt[q] = g.c; gt[q + 1] = g.w; gt[q + 2] = g.y0; gt[q + 3] = g.h; gt.writeUInt32LE(Math.round(g.adv * 256), q + 4); g.d.forEach((a, k) => gt.writeUInt32LE(add(Buffer.from(a)), q + 8 + k * 4)); });
    const kt = Buffer.alloc(f.kern.length * 4); f.kern.sort((a, b) => a[0] - b[0] || a[1] - b[1]).forEach((k, i) => { kt[i * 4] = k[0]; kt[i * 4 + 1] = k[1]; kt.writeInt16LE(k[2], i * 4 + 2); }); return `{ ${f.h}, ${f.G.length}, ${add(gt)}, ${f.kern.length}, ${add(kt)} }`; });
  head.push(`#define TYPES ${rows.length}\nstatic const struct { int height, glyphs; uint32_t at; int kerns; uint32_t kern_at; } TYPE[TYPES] = { ${rows.join(', ')} };`);
  fs.writeFileSync(HERE + '/trader.bin', Buffer.concat(all));
  fs.writeFileSync(HERE + '/pictures.h', `// Written by tools/bake.js: where things are in trader.bin\n#pragma once\n#define TEX_W ${TW}\n#define TEX_H ${TH}\n#define ROCK_W ${RW}\n#define ROCK_TURNS ${TURNS}\n${head.join('\n')}\n`);
  console.log(size >> 10, 'KB');
})();
