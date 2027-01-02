// Plays a script in trader.wasm and saves pictures. Usage: node web/play.js <folder with trader.wasm> <script> <out folder>
// g x y: at another star, e page n: opens a page (only if built with -DTESTS), h ship parts: another ship, c credits day world parts relics: sets them, t x y: tap, w n: wait n frames, s name: picture, l x y: tilt, d x y dx dy n: drag, c credits: give, x expression
const fs = require('fs'), zlib = require('zlib'); const [, , dir, script, out] = process.argv;
const png = (px, w, h) => { const raw = Buffer.alloc((w * 4 + 1) * h); for (let y = 0; y < h; y++) Buffer.from(px.buffer, px.byteOffset + y * w * 4, w * 4).copy(raw, y * (w * 4 + 1) + 1); const ch = (t, d) => { const b = Buffer.concat([Buffer.from(t), d]), o = Buffer.alloc(b.length + 8); o.writeUInt32BE(d.length); b.copy(o, 4); o.writeUInt32BE(zlib.crc32(b) >>> 0, b.length + 4); return o; }; const i = Buffer.alloc(13); i.writeUInt32BE(w); i.writeUInt32BE(h, 4); i[8] = 8; i[9] = 6; return Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), ch('IHDR', i), ch('IDAT', zlib.deflateSync(raw)), ch('IEND', Buffer.alloc(0))]); };
(async () => {
  const wasi = new Proxy({}, { get: () => () => 0 }), { instance } = await WebAssembly.instantiate(fs.readFileSync(dir + '/trader.wasm'), { wasi_snapshot_preview1: wasi }), e = instance.exports; e._initialize?.();
  const give = b => { const p = e.room(b.length); new Uint8Array(e.memory.buffer).set(b, p); return p; }, letters = give(zlib.gunzipSync(fs.readFileSync(dir + '/letters.gz'))), keys = give(zlib.gunzipSync(fs.readFileSync(dir + '/keys.gz')));
  if (!e.setup(letters, keys, 0, 0, 600)) throw 'no start';
  let ms = 1e6, n = 0, sum = 0; const f = (k = 1) => { while (k--) { ms += 1000 / 60; e.frame(1 / 60, ms); n++; sum += e.pixels(); } };
  f(90);
  for (const l of fs.readFileSync(script, 'utf8').split('\n')) { const [c, ...a] = l.trim().split(/\s+/), v = a.map(Number);
    if (c === 't') { e.down(v[0], v[1], ms); f(3); e.up(); f(v[2] || 30); } if (c === 'w') f(v[0]); if (c === 'l') e.tilt(v[0], v[1]);
    if (c === 'd') { e.down(v[0], v[1], ms); for (let i = 1; i <= v[4]; i++) { e.move(v[0] + v[2] * i / v[4], v[1] + v[3] * i / v[4], ms); f(); } e.up(); f(5); }
    if (c === 'c') { const d = new DataView(e.memory.buffer, e.state()); d.setInt32(2, v[0], true); if (v[1]) d.setUint16(8, v[1], true); if (v[2] >= 0) d.setUint8(10, v[2]); if (v[3]) d.setUint8(12, v[3]); if (v[4]) d.setUint8(18, v[4]); d.setUint8(1, 1); f(3); } // credits, day, world, parts, relics
    if (c === 'g') { e.star(v[0], v[1]); f(v[2] || 90); } if (c === 'e') { e.test(v[0], v[1]); f(3); } if (c === 'h') { const d = new DataView(e.memory.buffer, e.state()); d.setUint8(60, v[0]); d.setUint8(12, v[1]); }
    if (c === 's') { fs.writeFileSync(`${out}/${a[0]}.png`, png(new Uint8Array(e.memory.buffer, e.picture(), 368 * 448 * 4), 368, 448)); console.log(a[0], 'pixels a frame', Math.round(sum / n)); n = sum = 0; } }
})();
