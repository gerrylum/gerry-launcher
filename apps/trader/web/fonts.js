// The launcher's letters without its pictures, so that they load quickly. Usage: node web/fonts.js <out folder>
const fs = require('fs'), path = require('path'), M = path.join(__dirname, '../../../launcher/main/');
const a = fs.readFileSync(M + 'assets.bin'), u = i => a.readUInt32LE(i), images = u(4), digits = u(8), fonts = u(12), keep = [[0, 64 + (images + digits) * 12 + fonts * 20]];
for (let i = 0; i < fonts; i++) { const h = 64 + (images + digits) * 12 + i * 20, n = u(h + 4), g = u(h + 8); keep.push([g, g + n * 16], [u(h + 16), u(h + 16) + u(h + 12) * 4]); for (let k = 0; k < n; k++) for (const o of [8, 12]) { const at = u(g + k * 16 + o); keep.push([at, at + a[g + k * 16 + 1] * a[g + k * 16 + 3]]); } }
const o = Buffer.alloc(a.length); for (const [x, y] of keep) a.copy(o, x, x, y);
const pack = b => require('zlib').gzipSync(b, { level: 9 });
const all = { letters: pack(o), keys: pack(fs.readFileSync(M + 'keys.bin')), trader: pack(fs.readFileSync(process.argv[2] + '/trader.wasm')) };
for (const k in all) fs.writeFileSync(`${process.argv[2]}/${k}.gz`, all[k]); // for play.js
fs.writeFileSync(process.argv[2] + '/data.js', Object.entries(all).map(([k, b]) => `const ${k}64 = "${b.toString('base64')}";\n`).join('')); // for the page: some servers only hand out known kinds of files
