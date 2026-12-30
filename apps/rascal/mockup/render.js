// A small 3D renderer: flat-coloured polygons, a depth buffer, haze with distance. No graphics chip or library needed.
// x right, y up, z into the screen. Colours are [r, g, b], 0 to 255.
const W = 368, H = 448, TAU = Math.PI * 2, clamp = (v, a, b) => Math.max(a, Math.min(b, v)), mix = (a, b, t) => a + (b - a) * t;
const hex = s => [1, 3, 5].map(i => parseInt(s.slice(i, i + 2), 16));
const rng = s => () => { s = s + 0x6D2B79F5 | 0; let t = Math.imul(s ^ s >>> 15, 1 | s); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
const fogAt = z => { const f = clamp((z - 12) / 46, 0, 1); return f * (2 - f); }, SPAN = 16;
class View {
  constructor(scale) {
    this.k = scale; this.w = Math.round(W * scale); this.h = Math.round(H * scale); this.img = new ImageData(this.w, this.h); this.px = new Uint32Array(this.img.data.buffer); this.depth = new Float32Array(this.w * this.h);
    this.lo = new Float32Array(this.h); this.hi = new Float32Array(this.h); this.S = new Float64Array(240); this.A = new Float64Array(240); this.B = new Float64Array(240); this.F = new Float64Array(12); this.polys = this.fills = 0;
  }
  camera(x, y, z, pitch, roll = 0) { this.c = [x, y, z]; this.sp = Math.sin(pitch); this.cp = Math.cos(pitch); this.f = 386 * this.k; this.polys = this.fills = 0; this.depth.fill(0); this.sr = Math.sin(roll); this.cr = Math.cos(roll); this.glows = []; }
  setup(p, at, na, persp) { // turns a flat shape into screen rows (lo, hi) and slopes (F: value, across, down; first 1/z, then each of the na values)
    const [cx, cy, cz] = this.c, A = this.A, B = this.B, near = .3, n = p.length / 3, st = 3 + na; let m = 0;
    for (let i = 0; i < n; i++) { const x = p[i * 3] - cx, y = p[i * 3 + 1] - cy, z = p[i * 3 + 2] - cz, v = y * this.cp + z * this.sp, o = i * st; A[o] = x * this.cr - v * this.sr; A[o + 1] = x * this.sr + v * this.cr; A[o + 2] = z * this.cp - y * this.sp; for (let j = 0; j < na; j++) A[o + 3 + j] = at[i * na + j]; }
    for (let i = 0; i < n; i++) { // cut off what is behind the camera
      const a = i * st, b = (i + 1) % n * st, za = A[a + 2], zb = A[b + 2];
      if (za >= near) { for (let j = 0; j < st; j++) B[m * st + j] = A[a + j]; m++; }
      if (za >= near !== zb >= near) { const t = (near - za) / (zb - za); for (let j = 0; j < st; j++) B[m * st + j] = A[a + j] + (A[b + j] - A[a + j]) * t; B[m * st + 2] = near; m++; }
    }
    if (m < 3) return false;
    const S = this.S, { lo, hi, w, h, F } = this; let x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
    for (let i = 0; i < m; i++) { const o = i * st, q = 1 / B[o + 2], X = S[o] = w / 2 + this.f * B[o] * q, Y = S[o + 1] = h / 2 - this.f * B[o + 1] * q; S[o + 2] = q; for (let j = 3; j < st; j++) S[o + j] = persp ? B[o + j] * q : B[o + j]; if (X < x0) x0 = X; if (X > x1) x1 = X; if (Y < y0) y0 = Y; if (Y > y1) y1 = Y; }
    if (x1 < 0 || x0 > w || y1 < 0 || y0 > h) return false;
    let best = 0, bi = 1; for (let i = 1; i < m - 1; i++) { const a = i * st, b = a + st, e = Math.abs((S[a] - S[0]) * (S[b + 1] - S[1]) - (S[b] - S[0]) * (S[a + 1] - S[1])); if (e > best) { best = e; bi = i; } }
    if (best < .02) return false;
    const a = bi * st, b = a + st, ax = S[a] - S[0], ay = S[a + 1] - S[1], bx = S[b] - S[0], by = S[b + 1] - S[1], det = ax * by - bx * ay;
    for (let j = 0; j <= na; j++) { const u = S[a + 2 + j] - S[2 + j], v = S[b + 2 + j] - S[2 + j], gx = (u * by - v * ay) / det, gy = (ax * v - bx * u) / det; F[j * 3] = S[2 + j] + (.5 - S[0]) * gx + (.5 - S[1]) * gy; F[j * 3 + 1] = gx; F[j * 3 + 2] = gy; }
    const t = Math.max(0, Math.ceil(y0 - .5)), e = Math.min(h - 1, Math.floor(y1 - .5)); if (e < t) return false; this.t = t; this.e = e;
    for (let y = t; y <= e; y++) { lo[y] = 1e9; hi[y] = -1e9; }
    for (let i = 0; i < m; i++) { let a = i * st, c = (i + 1) % m * st; if (S[a + 1] > S[c + 1]) { const q = a; a = c; c = q; } const dy = S[c + 1] - S[a + 1]; if (dy < 1e-6) continue; const s = (S[c] - S[a]) / dy, u = Math.max(t, Math.ceil(S[a + 1] - .5)), v = Math.min(e, Math.ceil(S[c + 1] - .5) - 1); let x = S[a] + (u + .5 - S[a + 1]) * s; for (let y = u; y <= v; y++, x += s) { if (x < lo[y]) lo[y] = x; if (x > hi[y]) hi[y] = x; } }
    this.polys++; return true;
  }
  poly(p, r, g, b, bias = 1) { // one flat colour
    if (!this.setup(p, null, 0)) return; const { lo, hi, w, F, depth: D, px: P } = this, col = 0xff000000 | (b << 16) | (g << 8) | r, s = F[1] * bias;
    for (let y = this.t; y <= this.e; y++) { const l = Math.max(0, Math.ceil(lo[y] - .5)), q = Math.min(w - 1, Math.ceil(hi[y] - .5) - 1); if (q < l) continue; let z = (F[0] + l * F[1] + y * F[2]) * bias, i = y * w + l; const end = y * w + q; this.fills += q - l + 1; for (; i <= end; i++, z += s) if (z > D[i]) { D[i] = z; P[i] = col; } }
  }
  tex(p, uv, mat, bias = 1) { // a picture stretched over the shape. Colours come from a table made for this light and 32 steps of haze
    if (!this.setup(p, uv, 2, true)) return; const { lo, hi, w, F, depth: D, px: P } = this, T = mat.t, lut = mat.lut, [z0, zx, zy, u0, ux, uy, v0, vx, vy] = F, s = zx * bias;
    for (let y = this.t; y <= this.e; y++) {
      const l = Math.max(0, Math.ceil(lo[y] - .5)), q = Math.min(w - 1, Math.ceil(hi[y] - .5) - 1); if (q < l) continue; this.fills += q - l + 1;
      let Q = z0 + l * zx + y * zy, U = u0 + l * ux + y * uy, V = v0 + l * vx + y * vy, u = U / Q, v = V / Q, i = y * w + l; const stop = y * w + q + 1;
      while (i < stop) {
        const n = Math.min(SPAN, stop - i), Q2 = Q + n * zx, U2 = U + n * ux, V2 = V + n * vx, u2 = U2 / Q2, v2 = V2 / Q2, z = 1 / Q, ax = Math.abs(u2 - u) + Math.abs(v2 - v), ay = Math.abs((uy - u * zy) * z) + Math.abs((vy - v * zy) * z), rho = Math.sqrt(ax / n * ay) + .25 * Math.max(ax / n, ay);
        let lv = 0; while (rho > 1.5 * (1 << lv) && lv < T.top) lv++;
        const k = 1 / (1 << lv), size = T.n >> lv, sh = T.s - lv, mask = size - 1, d = T.mips[lv], L = Math.min(31, fogAt(z) * 32 | 0) << 6; let a = (u * k - Math.floor(u * k / size) * size) * 65536 | 0, b = (v * k - Math.floor(v * k / size) * size) * 65536 | 0, zz = Q * bias; const da = (u2 - u) * k / n * 65536 | 0, db = (v2 - v) * k / n * 65536 | 0;
        for (const e = i + n; i < e; i++, zz += s, a += da, b += db) if (zz > D[i]) { D[i] = zz; P[i] = lut[L | d[(b >> 16 & mask) << sh | a >> 16 & mask]]; }
        Q = Q2; U = U2; V = V2; u = u2; v = v2;
      }
    }
  }
  glow(p, r, g, b, bias = 1.004) { // adds light, brightest in the middle. p has four corners
    if (!this.setup(p, GLOW_UV, 2, true)) return; const { lo, hi, w, F, depth: D, px: P } = this, [z0, zx, zy, u0, ux, uy, v0, vx, vy] = F, s = zx * bias;
    for (let y = this.t; y <= this.e; y++) {
      const l = Math.max(0, Math.ceil(lo[y] - .5)), q = Math.min(w - 1, Math.ceil(hi[y] - .5) - 1); if (q < l) continue; this.fills += q - l + 1; let Q = z0 + l * zx + y * zy, U = u0 + l * ux + y * uy, V = v0 + l * vx + y * vy, u = U / Q, v = V / Q, i = y * w + l; const stop = y * w + q + 1;
      while (i < stop) { const n = Math.min(SPAN, stop - i), Q2 = Q + n * zx, U2 = U + n * ux, V2 = V + n * vx, u2 = U2 / Q2, v2 = V2 / Q2; let zz = Q * bias, a = u, c = v; const da = (u2 - u) / n, dc = (v2 - v) / n;
        for (const e = i + n; i < e; i++, zz += s, a += da, c += dc) { const f = GLOW[(c & 127) << 7 | a & 127]; if (f && zz > D[i]) { const o = P[i], m = o & 255, h = o >> 8 & 255, j = o >> 16 & 255, x = m + (r * f * (90 + m) >> 15), t = h + (g * f * (90 + h) >> 15), k = j + (b * f * (90 + j) >> 15); P[i] = 0xff000000 | (k > 255 ? 255 : k) << 16 | (t > 255 ? 255 : t) << 8 | (x > 255 ? 255 : x); } }
        Q = Q2; U = U2; V = V2; u = u2; v = v2; }
    }
  }
  skin(p, at, T, ramps) { // smooth shading: each corner has u, v and brightness 0 to 63; the picture says which colour ramp, and how rough
    if (!this.setup(p, at, 3)) return; const { lo, hi, w, F, depth: D, px: P } = this, d = T.d, mask = T.n - 1, sh = T.s;
    for (let y = this.t; y <= this.e; y++) { const l = Math.max(0, Math.ceil(lo[y] - .5)), q = Math.min(w - 1, Math.ceil(hi[y] - .5) - 1); if (q < l) continue; this.fills += q - l + 1; let z = F[0] + l * F[1] + y * F[2], u = F[3] + l * F[4] + y * F[5], v = F[6] + l * F[7] + y * F[8], b = F[9] + l * F[10] + y * F[11], i = y * w + l; for (const e = y * w + q; i <= e; i++, z += F[1], u += F[4], v += F[7], b += F[10]) if (z > D[i]) { D[i] = z; const t = d[(v & mask) << sh | u & mask], g = b + (t & 15) - 8; P[i] = ramps[(t >> 4) << 6 | (g < 0 ? 0 : g > 63 ? 63 : g)]; } }
  }
  dist(z) { return z - this.c[2]; }
  paint(p, col, k, z, bias) { const g = this.fog, q = fogAt(this.dist(z)); this.poly(p, clamp(mix(col[0] * k[0], g[0], q), 0, 255) | 0, clamp(mix(col[1] * k[1], g[1], q), 0, 255) | 0, clamp(mix(col[2] * k[2], g[2], q), 0, 255) | 0, bias); }
  box(x0, x1, y0, y1, z0, z1, col, o = {}) { // col is a colour, or the name of a picture and a colour to tint it
    const L = this.light, [cx, cy, cz] = this.c, b = o.bias; if (z1 < cz + .3) return; const top = o.top || col, M = this.mats;
    const f = (p, c, k, z, u) => { if (!c.pic) return this.paint(p, c, L[k], z, b); const m = M(c, k), d = m.t.per, uv = []; for (let i = 0; i < 4; i++) uv.push((u === 2 ? p[i * 3 + 2] : p[i * 3]) * d, (u === 1 ? p[i * 3 + 2] : p[i * 3 + 1]) * -d); this.tex(p, uv, m, b); };
    if (cz < z0) f([x0, y0, z0, x1, y0, z0, x1, y1, z0, x0, y1, z0], col, 'front', z0, 0);
    if (cy > y1) f([x0, y1, z0, x1, y1, z0, x1, y1, z1, x0, y1, z1], top, 'top', (z0 + z1) / 2, 1);
    if (cx < x0) f([x0, y0, z0, x0, y1, z0, x0, y1, z1, x0, y0, z1], col, 'left', (z0 + z1) / 2, 2);
    if (cx > x1) f([x1, y0, z0, x1, y1, z0, x1, y1, z1, x1, y0, z1], col, 'right', (z0 + z1) / 2, 2);
  }
}
const GLOW_UV = [0, 0, 127.9, 0, 127.9, 127.9, 0, 127.9], GLOW = new Uint8Array(16384); for (let y = 0; y < 128; y++) for (let x = 0; x < 128; x++) { const r = Math.min(1, Math.hypot(x - 63.5, y - 63.5) / 63.5); GLOW[y << 7 | x] = 255 * (1 - r) ** 2 * (1 - r * r * .3); }
