// Paints the game's pictures in a browser, from the code of the mockup, and packs them into rascal.bin. Also makes icon.png.
// Usage: node assets.js   (needs Playwright with Chromium, and the network for the lettering of the title)
const { chromium } = require('playwright'), fs = require('fs'), path = require('path');
const inPage = async () => {
  const canvases = (() => { const was = window.reduce; window.reduce = (c, per) => ({ c, per }); const t = pictures(); window.reduce = was; return t; })();
  const read = c => c.getContext('2d', { willReadFrequently: true }).getImageData(0, 0, c.width, c.height).data;
  const fit = (c, n) => { let a = c; while (a.width > n) { const b = cv(a.width / 2, a.width / 2); b.getContext('2d').drawImage(a, 0, 0, b.width, b.height); a = b; } return a; };
  // a picture is seven numbers a pixel: colour, own light, and 1 where the building's colour does not count
  const seven = (base, own, plain) => { const n = base.width, a = read(base), b = own && read(own), p = plain && read(plain), o = new Float32Array(n * n * 7); for (let i = 0; i < n * n; i++) { for (let j = 0; j < 3; j++) { o[i * 7 + j] = a[i * 4 + j]; o[i * 7 + 3 + j] = b ? b[i * 4 + j] : 0; } o[i * 7 + 6] = p ? p[i * 4] : 0; } return { n, d: o }; };
  const pack = (t, per, least = 8) => {
    const levels = [t.d]; for (let s = t.n >> 1; s >= least; s >>= 1) { const a = levels[levels.length - 1], w = s * 2, b = new Float32Array(s * s * 7); for (let y = 0; y < s; y++) for (let x = 0; x < s; x++) for (let j = 0; j < 7; j++) b[(y * s + x) * 7 + j] = (a[(y * 2 * w + x * 2) * 7 + j] + a[(y * 2 * w + x * 2 + 1) * 7 + j] + a[((y * 2 + 1) * w + x * 2) * 7 + j] + a[((y * 2 + 1) * w + x * 2 + 1) * 7 + j]) / 4; levels.push(b); }
    const all = levels.flatMap(a => Array.from({ length: a.length / 7 }, (_, i) => a.subarray(i * 7, i * 7 + 7))); let boxes = [all.map((_, i) => i)];
    while (boxes.length < 64) { let k = -1, ax = 0, bs = 0; boxes.forEach((q, i) => { for (let j = 0; j < 7; j++) { let lo = 1e9, hi = -1; for (const p of q) { const v = all[p][j]; if (v < lo) lo = v; if (v > hi) hi = v; } const s = (hi - lo) * q.length ** .4; if (s > bs) { bs = s; k = i; ax = j; } } }); if (k < 0) break; const q = boxes[k]; q.sort((a, b) => all[a][ax] - all[b][ax]); let m = 0; for (const p of q) m += all[p][ax]; m /= q.length; let h = q.findIndex(p => all[p][ax] > m); if (h < 1) h = q.length >> 1; boxes.splice(k, 1, q.slice(0, h), q.slice(h)); }
    const idx = new Uint8Array(all.length), pal = []; boxes.forEach((q, i) => { const s = new Float32Array(7); for (const p of q) { idx[p] = i; for (let j = 0; j < 7; j++) s[j] += all[p][j]; } for (let j = 0; j < 7; j++) pal.push(Math.round(s[j] / q.length)); pal.push(0); }); while (pal.length < 512) pal.push(0);
    return { n: t.n, per, levels: levels.length, bytes: [...pal, ...idx] };
  };
  const brick = fit(canvases.brick.c, 128), R = [23, 19, 82, 90], cell = name => {
    const src = canvases[name].c, lit = name !== 'dark0', base = cv(128, 128), own = cv(128, 128), plain = cv(128, 128), b = base.getContext('2d'), o = own.getContext('2d'), p = plain.getContext('2d'); b.imageSmoothingQuality = o.imageSmoothingQuality = 'high'; b.drawImage(brick, 0, 0); b.drawImage(src, ...R); o.fillStyle = '#000'; o.fillRect(0, 0, 128, 128); p.fillStyle = '#000'; p.fillRect(0, 0, 128, 128); p.fillStyle = '#fff'; p.fillRect(...R);
    if (lit) { const k = v => v / 128, I = [R[0] + k(16) * R[2], R[1] + k(20) * R[3], k(96) * R[2], k(92) * R[3]], d = b.getImageData(0, 0, 128, 128), e = o.getImageData(0, 0, 128, 128); for (let y = 0; y < 128; y++) for (let x = 0; x < 128; x++) { const dx = Math.max(I[0] - x, x - I[0] - I[2] + 1, 0), dy = Math.max(I[1] - y, y - I[1] - I[3] + 1, 0), r = Math.hypot(dx, dy), i = (y * 128 + x) * 4; if (r === 0) { for (let j = 0; j < 3; j++) { e.data[i + j] = d.data[i + j]; d.data[i + j] = 0; } continue; } const f = Math.max(0, 1 - r / 40) ** 2 * .95; [255, 150, 66].forEach((c, j) => { e.data[i + j] = c * f * (d.data[i + j] / 255 * .85 + .1); }); } b.putImageData(d, 0, 0); o.putImageData(e, 0, 0); }
    return { base, own, plain };
  };
  const flat = c => { const z = cv(c.width, c.height); z.getContext('2d').fillRect(0, 0, c.width, c.height); return seven(c, z, z); }, cells = ['dark0', 'lit0', 'lit1', 'lit2'].map(cell);
  const mix4 = k => { const c = cv(512, 512), x = c.getContext('2d'); for (let j = 0; j < 4; j++) for (let i = 0; i < 4; i++) x.drawImage(cells[PATTERN[j][i]][k], i * 128, j * 128); return c; };
  const PATTERN = [[0, 1, 0, 3], [2, 0, 0, 1], [0, 3, 1, 0], [0, 0, 2, 0]], T = [];
  const add = (c, per, least) => T.push(pack(c, per, least)); add(flat(brick), 128 / 1.75); add(seven(mix4('base'), mix4('own'), mix4('plain')), 128 / 1.75, 16);
  for (const k of ['slate', 'metal', 'gravel']) add(flat(fit(canvases[k].c, 128)), canvases[k].per / 2); for (const k of ['stone', 'wood']) add(flat(fit(canvases[k].c, 64)), canvases[k].per / 2);
  const coats = ['body', 'head', 'sit', 'limb', 'tail', 'thigh', 'plain'].map(k => ({ n: COATS[k].n, bytes: [...COATS[k].d] }));
  await Promise.all(['50px Yellowtail', '20px "Lilita One"'].map(f => document.fonts.load(f, 'Rooftop Rascal')));
  const five = d => { const o = []; for (let i = 0; i < d.length; i += 4) { const v = Math.min(31, d[i] + 4 >> 3) << 11 | Math.min(63, d[i + 1] + 2 >> 2) << 5 | Math.min(31, d[i + 2] + 4 >> 3); o.push(v & 255, v >> 8); } return o; };
  const skies = MOODS.map(m => { // 256 colours, with a little noise so that the steps do not show
    const b = backdrop(m, 1), w = b.w, h = 200, src = new Uint8Array(b.px.buffer), px = [], r = rng(8), seen = new Map(); for (let i = 0; i < w * h; i++) { const n = (r() - .5) * 5, q = [0, 1, 2].map(j => clamp(src[i * 4 + j] + n, 0, 255)); const k = (q[0] >> 3) << 11 | (q[1] >> 2) << 5 | q[2] >> 3; px.push(k); seen.set(k, (seen.get(k) || 0) + 1); }
    const un = k => [k >> 11 << 3, (k >> 5 & 63) << 2, (k & 31) << 3]; let boxes = [[...seen]]; while (boxes.length < 256) { let k = -1, ax = 0, bs = 0; boxes.forEach((q, i) => { for (let j = 0; j < 3; j++) { let lo = 999, hi = -1; for (const p of q) { const v = un(p[0])[j]; lo = Math.min(lo, v); hi = Math.max(hi, v); } const s = (hi - lo) * Math.sqrt(q.reduce((a, p) => a + p[1], 0)); if (s > bs) { bs = s; k = i; ax = j; } } }); if (k < 0) break; const q = boxes[k].sort((a, b) => un(a[0])[ax] - un(b[0])[ax]); let tot = q.reduce((a, p) => a + p[1], 0) / 2, c = 0; while (c < q.length - 2 && (tot -= q[c][1]) > 0) c++; boxes.splice(k, 1, q.slice(0, c + 1), q.slice(c + 1)); }
    const at = new Map(), pal = []; boxes.forEach((q, i) => { let n = 0, s = [0, 0, 0]; for (const [k, m] of q) { at.set(k, i); n += m; un(k).forEach((v, j) => { s[j] += v * m; }); } const c = s.map(v => v / n), v = (c[0] + 4 >> 3) << 11 | (c[1] + 2 >> 2) << 5 | c[2] + 4 >> 3; pal.push(Math.min(v, 65535) & 255, v >> 8 & 255); }); while (pal.length < 512) pal.push(0); return { w, h, bytes: [...pal, ...px.map(k => at.get(k))] };
  });
  const L = cv(330, 84), lx = L.getContext('2d'); lx.shadowColor = '#ff7a1a'; lx.shadowBlur = 16; say(lx, 'Rooftop Rascal', 165, 42, '53px Yellowtail', '#ffe3bd', 'center'); lx.shadowBlur = 0; say(lx, 'Rooftop Rascal', 165, 42, '53px Yellowtail', '#ffe3bd', 'center'); const ld = read(L), logo = { w: 330, h: 84, bytes: [...five(ld), ...Array.from({ length: 330 * 84 }, (_, i) => ld[i * 4 + 3])] };
  const v = new View(2), g = new Game(7), c = cv(736, 896); g.t = 1; draw(v, g, MOODS[0]); c.getContext('2d').putImageData(v.img, 0, 0); const ic = cv(256, 256), x = ic.getContext('2d'); x.beginPath(); x.roundRect(0, 0, 256, 256, 60); x.clip(); x.imageSmoothingQuality = 'high'; x.drawImage(c, 204, 396, 330, 330, 0, 0, 256, 256);
  return { T, coats, skies, logo, pattern: PATTERN, icon: ic.toDataURL().split(',')[1] };
};
(async () => {
  const b = await chromium.launch(), p = await b.newPage(); p.on('pageerror', e => { throw e; });
  await p.setContent('<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Yellowtail&family=Lilita+One&display=swap"><p style="font-family:Yellowtail">Rooftop</p>');
  for (const f of ['render', 'textures', 'cat', 'game', 'city']) await p.addScriptTag({ path: path.join(__dirname, 'mockup', f + '.js') });
  const r = await p.evaluate(inPage); await b.close();
  const parts = [], dir = []; let at = 16 + (r.T.length + r.coats.length + 4) * 16; const put = (a, x, y, f) => { const d = Buffer.from(a), h = Buffer.alloc(16); h.writeUInt32LE(at, 0); h.writeUInt32LE(x, 4); h.writeUInt32LE(y, 8); h.writeFloatLE(f, 12); dir.push(h); const pad = Buffer.alloc((16 - d.length % 16) % 16); parts.push(d, pad); at += d.length + pad.length; };
  for (const t of r.T) put(t.bytes, t.n, t.levels, t.per); for (const c of r.coats) put(c.bytes, c.n, 0, 0); for (const s of r.skies) put(s.bytes, s.w, s.h, 0); put(r.logo.bytes, r.logo.w, r.logo.h, 0);
  const head = Buffer.alloc(16); head.write('RSC1'); head.writeUInt32LE(r.T.length, 4); head.writeUInt32LE(r.coats.length, 8); r.pattern.flat().forEach((v, i) => { head[12 + (i >> 2)] |= v << (i & 3) * 2; });
  fs.writeFileSync(path.join(__dirname, 'rascal.bin'), Buffer.concat([head, ...dir, ...parts])); fs.writeFileSync(path.join(__dirname, 'icon.png'), Buffer.from(r.icon, 'base64')); console.log(at, 'bytes');
})();
