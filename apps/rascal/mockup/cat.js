// The cat, built again for every frame from tubes and balls. Local units: y up from the feet, z forward, 58 to a world unit.
const V3 = { sub: (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]], cross: (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]], dot: (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2], unit: a => { const l = Math.hypot(...a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; } };
function curve(pts, rad, per) {
  const P = [], n = pts.length - 1, g = i => pts[clamp(i, 0, n)];
  for (let i = 0; i < n; i++) for (let k = 0; k < per + (i === n - 1); k++) { const t = k / per, a = g(i - 1), b = g(i), d = g(i + 1), e = g(i + 2); P.push([0, 1, 2].map(j => .5 * (2 * b[j] + (d[j] - a[j]) * t + (2 * a[j] - 5 * b[j] + 4 * d[j] - e[j]) * t * t + (3 * b[j] - a[j] - 3 * d[j] + e[j]) * t * t * t)).concat(mix(rad[i], rad[i + 1], t))); }
  return P;
}
const PB = new Float64Array(9), AB = new Float64Array(9);
function tri(v, a, u0, v0, b, u1, v1, c, u2, v2, T, ramps) { const p = a.w, q = b.w, s = c.w; PB[0] = p[0]; PB[1] = p[1]; PB[2] = p[2]; PB[3] = q[0]; PB[4] = q[1]; PB[5] = q[2]; PB[6] = s[0]; PB[7] = s[1]; PB[8] = s[2]; AB[0] = u0; AB[1] = v0; AB[2] = a.b; AB[3] = u1; AB[4] = v1; AB[5] = b.b; AB[6] = u2; AB[7] = v2; AB[8] = c.b; v.skin(PB, AB, T, ramps); }
function cat3(v, po, pal, at) { // at: {x, y, z, yaw, s}
  const S = (at.s || 1) / 58, cy = Math.cos(at.yaw || 0), sy = Math.sin(at.yaw || 0), tilt = po.tilt || 0, ct = Math.cos(tilt), st = Math.sin(tilt), lean = po.lean || 0, L = v.light, cam = v.c;
  const world = p => { const y0 = p[1] - 28, y = y0 * ct + p[2] * st + 28, z = p[2] * ct - y0 * st, x = p[0] + lean * y; return [at.x + (x * cy + z * sy) * S, at.y + y * S, at.z + (z * cy - x * sy) * S]; };
  const face = (pts, col, mid, bias) => { // mid: a point inside, so that the outside is known
    const w = pts.map(world), m = world(mid); let n = V3.unit(V3.cross(V3.sub(w[1], w[0]), V3.sub(w[2], w[0]))); if (V3.dot(n, V3.sub(w[0], m)) < 0) n = n.map(a => -a);
    const e = V3.unit(V3.sub(cam, w[0])), nv = V3.dot(n, e); if (nv < -.02) return; const d = Math.max(0, V3.dot(n, L.dir)), r = (1 - clamp(nv, 0, 1)) ** 2.2 * clamp(V3.dot(n, L.dir) + .35, 0, 1) * L.rimK;
    const c = [0, 1, 2].map(i => clamp(mix(col[i] * (L.amb[i] + L.dif[i] * d), L.rim[i], r), 0, 255) | 0); v.poly(w.flat(), c[0], c[1], c[2], bias);
  };
  const ramps = L.ramps || (L.ramps = (() => { const q = new Uint32Array(192); [pal.fur, pal.stripe, pal.light].forEach((c, m) => { for (let i = 0; i < 64; i++) { const t = i / 63, v = [0, 1, 2].map(j => clamp(t < .72 ? c[j] * mix(L.amb[j] * .5, L.amb[j] + L.dif[j], t / .72) : mix(c[j] * (L.amb[j] + L.dif[j]), L.rim[j], (t - .72) / .28 * .75), 0, 255) | 0); q[m << 6 | i] = 0xff000000 | v[2] << 16 | v[1] << 8 | v[0]; } }); return q; })());
  const flat = V3.unit([L.dir[0], L.dir[1], L.dir[2]]), vert = (p, n) => { const w = world(p), o = world([0, 0, 0]), e = world(n), m = V3.unit(V3.sub(e, o)), nv = V3.dot(m, V3.unit(V3.sub(cam, w))), d = V3.dot(m, flat); return { w, nv, b: 63 * (.2 + .22 * Math.max(0, m[1] * .5 + .5) + .32 * Math.max(0, d) + (1 - clamp(nv, 0, 1)) ** 3 * clamp(d + .4, 0, 1) * .42 * L.rimK) }; };
  const patch = (g, coat) => { const R = g.length - 1, S = g[0].length - 1, n = COATS[coat].n, T = COATS[coat]; for (let i = 0; i < R; i++) for (let k = 0; k < S; k++) { const a = g[i][k], b = g[i][k + 1], c = g[i + 1][k + 1], d = g[i + 1][k]; if (a.nv < -.15 && b.nv < -.15 && c.nv < -.15 && d.nv < -.15) continue; const u = k / S * n, u2 = (k + 1) / S * n - .01, t = i / R * n, t2 = (i + 1) / R * n - .01; tri(v, a, u, t, b, u2, t, c, u2, t2, T, ramps); tri(v, a, u, t, c, u2, t2, d, u, t2, T, ramps); } };
  const tube = (pts, rad, sides, per, coat, wide = 1) => {
    const P = curve(pts, rad, per), N = P.length - 1, frame = i => { const t = V3.unit(V3.sub(P[Math.min(N, i + 1)], P[Math.max(0, i - 1)])), u = V3.unit([1 - t[0] * t[0], -t[0] * t[1], -t[0] * t[2]]); return [t, u, V3.cross(t, u)]; };
    const ring = (i, off, sc) => { const p = P[i], [t, u, n] = frame(i); return Array.from({ length: sides + 1 }, (_, k) => { const a = k / sides * TAU, c = Math.cos(a), s = Math.sin(a), q = [0, 1, 2].map(j => p[j] + t[j] * off * p[3] + (u[j] * c * wide - n[j] * s) * p[3] * sc), m = [0, 1, 2].map(j => u[j] * c * sc - n[j] * s * sc + t[j] * off * 1.4); return vert(q, m); }); };
    patch([ring(0, -.62, .12), ring(0, -.4, .7), ...P.map((_, i) => ring(i, 0, 1)), ring(N, .4, .7), ring(N, .62, .12)], coat);
  };
  const ball = (o, r, rings, sides, coat) => patch(Array.from({ length: rings + 1 }, (_, i) => Array.from({ length: sides + 1 }, (_, k) => { const a = clamp(i / rings, .02, .98) * Math.PI, b = k / sides * TAU, n = [Math.sin(a) * Math.cos(b), Math.sin(a) * Math.sin(b), -Math.cos(a)]; return vert(n.map((q, j) => o[j] + q * r[j]), n.map((q, j) => q / r[j])); })), coat);
  const F = pal.fur, K = pal.stripe;
  const leg = (x, hip, foot, bend, r) => { let dz = foot[0] - hip[0], dy = foot[1] - hip[1], l = Math.hypot(dz, dy), s = 15.5; if (l > 30.5) { dz *= 30.5 / l; dy *= 30.5 / l; l = 30.5; } const h = Math.sqrt(Math.max(0, s * s - l * l / 4)), kz = hip[0] + dz / 2 - dy / l * h * bend, ky = hip[1] + dy / 2 + dz / l * h * bend, fz = hip[0] + dz, fy = hip[1] + dy; tube([[x * .8, hip[1], hip[0]], [x, ky, kz], [x, fy + 4, fz]], r, 8, 2, 'limb'); ball([x, fy + 3.2, fz + 2], [4.6, 3.4, 6], 4, 7, 'plain'); };
  const head = (o, turn = 0, nod = 0) => {
    const T = p => { const a = p[0] - o[0], b = p[1] - o[1], c = p[2] - o[2], b2 = b * Math.cos(nod) + c * Math.sin(nod), c2 = c * Math.cos(nod) - b * Math.sin(nod); return [o[0] + a * Math.cos(turn) + c2 * Math.sin(turn), o[1] + b2, o[2] + c2 * Math.cos(turn) - a * Math.sin(turn)]; };
    const base = face; const F3 = (p, c, m, b) => base(p.map(T), c, T(m), b);
    const n = 8, sd = 14, r = [15.5, 13, 13], q = (i, k) => { const a = i / n * Math.PI, b = (k + .5) / sd * TAU; return [o[0] + Math.sin(a) * Math.cos(b) * r[0], o[1] + Math.sin(a) * Math.sin(b) * r[1], o[2] - Math.cos(a) * r[2]]; };
    patch(Array.from({ length: 11 }, (_, i) => Array.from({ length: 17 }, (_, k) => { const a = clamp(i / 10, .02, .98) * Math.PI, b = k / 16 * TAU, m = [Math.sin(a) * Math.cos(b), Math.sin(a) * Math.sin(b), -Math.cos(a)], z0 = T(o), z1 = T(o.map((q, j) => q + m[j] / r[j] * 10)); return vert(T(o.map((q, j) => q + m[j] * r[j])), V3.sub(z1, z0)); })), 'head');
    for (const s of [-1, 1]) {
      const at = (x, y, z) => [o[0] + s * x, o[1] + y, o[2] + z], tip = at(12, 25, 1), a = at(3.2, 11, 4), b = at(14.6, 6, 4), c = at(9.5, 9, -5), m = at(9.4, 12, 1); F3([a, b, tip], F, m); F3([a, c, tip], F, m); F3([b, c, tip], K, m);
      const g = (u, w) => a.map((q, i) => a[i] * u[0] + b[i] * u[1] + tip[i] * u[2] + (i === 2 ? w : 0)); F3([g([.7, .16, .14], .5), g([.16, .7, .14], .5), g([.12, .14, .74], .5)], pal.ear, m, 1.004);
      const disc = (x, y, z, rx, ry, col, bi) => F3(Array.from({ length: 10 }, (_, i) => { const t = i / 10 * TAU, dx = Math.cos(t) * rx; return at(x + dx, y + Math.sin(t) * ry, z - dx * .5); }), col, o, bi);
      if (po.shut) disc(6.2, 1, 12, 3.6, .7, pal.line, 1.012); else { disc(6.2, 1.4, 11.9, 3.9, 4.3, pal.eye, 1.01); disc(6, 1.2, 12.1, 2.2, 3.7, pal.line, 1.014); disc(6.9, 3, 12.3, 1, 1.2, [255, 255, 255], 1.018); }
    }
    const z = o[2]; for (const s of [-1, 1]) { const m = [o[0] + s * 3.4, o[1] - 5.4, z + 10.5]; const rr = [4.6, 3.8, 4.4]; ball(T(m), rr, 6, 10, 'plain'); }
    { const Q = [235, 238, 250]; if (po.k === 'sit') for (const s of [-1, 1]) for (const a of [-1.4, 0, 1.4]) F3([[o[0] + s * 5, o[1] - 4.6 + a * .5, z + 13.4], [o[0] + s * 5, o[1] - 5.1 + a * .5, z + 13.4], [o[0] + s * 23, o[1] - 3.6 + a * 3, z + 7]], Q, [o[0] + s * 5, o[1] - 5, z + 8], 1.01); }
    F3([[o[0] - 2.4, o[1] - 1.4, z + 14.6], [o[0] + 2.4, o[1] - 1.4, z + 14.6], [o[0], o[1] - 4.2, z + 15.6]], pal.nose, o, 1.02);
  };
  const t = po.t || 0;
  if (po.k === 'sit') {
    const w = Math.sin(t * 1.7) * 5; tube([[0, 7, -16], [16, 4, -20], [27 + w * .3, 4, -8], [30 + w, 6 + Math.abs(w) * .4, 8]], [5.4, 5, 4.6, 3.8], 8, 3, 'tail');
    tube([[0, 13, -8], [0, 25, -5], [0, 38, 3], [0, 47, 8]], [14.5, 14, 11.5, 9], 14, 3, 'sit');
    ball([0, 30, 7], [7.5, 13, 8], 7, 10, 'thigh'); for (const s of [-1, 1]) { ball([s * 11, 11, -3], [8, 11.5, 13], 7, 10, 'thigh'); ball([s * 12, 3.4, 9], [5, 3.6, 7], 4, 7, 'plain'); tube([[s * 5.4, 28, 7], [s * 6, 14, 10], [s * 6, 4, 10]], [6, 4.8, 4.2], 8, 2, 'limb'); ball([s * 6, 3.4, 12], [5, 3.6, 6.4], 4, 7, 'plain'); }
    head([0, 57 + Math.sin(t * 1.7) * .5, 11], po.turn || 0, 0); return;
  }
  const c = Math.cos(po.p * TAU), wag = (q, d) => Math.sin((po.p + q) * TAU) * d; let arch = 0, dy = 0, h = [44, 36], feet, tl, side = 1;
  if (po.k === 'run') {
    arch = c * 4.5; dy = c * 2.5 + 1; h = [45 - c, 36 + c * 2]; const f = q => { const a = (po.p + q) * TAU; return [19 + Math.cos(a) * 19, Math.max(0, -Math.sin(a)) * 13]; }, b = q => { const a = (po.p + q) * TAU; return [-19 - Math.cos(a) * 19, Math.max(0, Math.sin(a)) * 13]; };
    feet = [b(.13), f(.13), b(0), f(0)]; tl = [[0, 31 + dy, -31], [wag(0, 3), 37, -43], [wag(-.15, 6), 49, -50], [wag(-.3, 10), 63, -52]];
  } else if (po.k === 'up') { feet = [[-38, 2], [32, 20], [-35, -1], [35, 17]]; h = [46, 36]; tl = [[0, 30, -31], [2, 27, -44], [4, 26, -56], [6, 31, -67]]; }
  else if (po.k === 'down') { arch = -3; feet = [[-25, 8], [33, 5], [-22, 6], [36, 3]]; h = [43, 36]; tl = [[0, 31, -31], [3, 41, -41], [5, 54, -45], [6, 68, -45]]; }
  else { dy = -15; feet = [[-36, 0], [40, 0], [-33, 0], [44, 0]]; h = [23, 36]; tl = [[0, 15, -31], [Math.sin(t * 20) * 3, 14, -44], [Math.sin(t * 20 - 1) * 6, 18, -56], [Math.sin(t * 20 - 2) * 9, 25, -66]]; side = 1.5; }
  const hp = [-20, 26 + dy], sh = [18, 25 + dy], R1 = [9, 5, 3.6], R2 = [6.6, 4.6, 3.6]; leg(-8 * side, hp, feet[0], -1, R1); leg(8 * side, hp, feet[2], -1, R1); leg(-7 * side, sh, feet[1], 1, R2); leg(7 * side, sh, feet[3], 1, R2);
  tube(tl, [5, 4.8, 4.5, 3.6], 8, 3, 'tail'); tube([[0, 29 + dy, -25], [0, 31 + arch * .8 + dy, -8], [0, 30 + arch * .4 + dy, 11], [0, 32 + dy, 23], [0, h[0] - 5, h[1] - 6]], [11.5, 11.5, 11.5, 11, 9], 14, 2, 'body', 1.02);
  head([0, h[0], h[1]], (po.look || 0), po.k === 'slide' ? .15 : 0);
}
