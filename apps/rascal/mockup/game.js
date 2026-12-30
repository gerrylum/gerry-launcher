// Rules and world. Three lanes; distances in world units.
const LANE = 1.3, ROOF = 2.35, lx = l => (l - 1) * LANE;
class Game {
  constructor(seed = 7) { this.best = 0; this.reset(seed); this.state = 'title'; }
  reset(seed) {
    Object.assign(this, { seed, r: rng(seed), z: 0, t: 0, lane: 1, x: 0, y: 0, vy: 0, vx: 0, ground: true, jumps: 0, slide: 0, coyote: 0, buffer: 0, fish: 0, bonus: 0, speed: 8.6, phase: 0, roofs: [], side: [[], []], strings: [], bits: [], state: 'run', dead: 0, how: '', cam: null });
    this.roofs.push(this.fill({ z: -8, l: 42, y: 0, s: 3 }, true)); this.more();
  }
  get metres() { return Math.floor(this.z / 2); }
  get score() { return this.metres + this.bonus; }
  fill(b, first) {
    const r = this.r; b.rows = []; b.fish = []; b.birds = []; b.planks = []; let z = b.z + (first ? 24 : 6 + this.speed * .55), end = b.z + b.l - 4 - this.speed * .25;
    while (z < end) {
      const q = r(), L = r() * 3 | 0, row = { z, k: ['', '', ''] };
      if (q < .3) { row.k[L] = 'tall'; if (r() < .6) row.k[(L + 1) % 3] = r() < .5 ? 'tall' : 'pot'; }
      else if (q < .55) row.k = [0, 1, 2].map(i => i === L && r() < .5 ? 'tall' : 'pot');
      else if (q < .82) { row.wash = true; row.s = r() * 1e6 | 0; }
      else { for (let i = 0; i < 4; i++) b.birds.push({ x: lx(L) + (r() - .5) * .9, z: z + i * .5, y: b.y }); }
      b.rows.push(row); const free = row.k.findIndex(k => !k), F = row.wash ? L : free < 0 ? row.k.indexOf('pot') : free, hop = !row.wash && free < 0;
      for (let i = -2; i < 3; i++) b.fish.push({ x: lx(F), y: b.y + (hop ? 1.75 - i * i * .22 : .5), z: z + i * 1.05 });
      z += this.speed * 1.05 + 2 + r() * 3;
    }
    return b;
  }
  more() {
    const r = this.r; let l = this.roofs[this.roofs.length - 1];
    while (l.z + l.l < this.z + 90) { const gap = this.speed * (.27 + r() * .12), y = clamp(l.y + (r() - .5) * 1.3, -1, 1), b = this.fill({ z: l.z + l.l + gap, l: 24 + r() * 26, y, s: r() * 1e6 | 0 }); if (r() < .45) { const L = r() * 3 | 0; b.planks.push({ lane: L, z0: b.z - gap - .3, z1: b.z + .3, ya: l.y, yb: y }); } else { const L = r() * 3 | 0; for (let i = 0; i < 4; i++) b.fish.push({ x: lx(L), z: b.z - gap + gap * i / 3, y: mix(l.y, y, i / 3) + 1.25 + Math.sin(i / 3 * Math.PI) * .5 }); } b.gap = gap; this.roofs.push(l = b); }
    while (this.roofs[0].z + this.roofs[0].l < this.z - 8) this.roofs.shift();
    for (const k of [0, 1]) { const S = this.side[k]; let e = S.length ? S[S.length - 1].z1 : -10; while (e < this.z + 90) { const l = 7 + r() * 8, low = r() < .42; S.push({ z0: e, z1: e + l, h: low ? -2.2 + r() * 1.6 : 1.5 + r() * 5, d: 3.9 + r() * .7, s: r() * 1e6 | 0, top: r() }); e += l + (r() < .3 ? 1.6 : 0); } while (S[0].z1 < this.z - 9) S.shift(); }
    let s = this.strings.length ? this.strings[this.strings.length - 1].z : 6; while (s < this.z + 80) { s += 15 + r() * 14; this.strings.push({ z: s, a: 3.5 + r() * .8, b: 3.5 + r() * .8, n: 11 }); } while (this.strings[0].z < this.z - 8) this.strings.shift();
  }
  roof(z) { return this.roofs.find(b => z >= b.z && z <= b.z + b.l); }
  floor(z, x) { const b = this.roof(z); if (b) return b.y; for (const q of this.roofs) for (const p of q.planks) if (z >= p.z0 && z <= p.z1 && Math.abs(x - lx(p.lane)) < .62) return mix(p.ya, p.yb, clamp((z - p.z0) / (p.z1 - p.z0), 0, 1)); return null; }
  start() { this.reset(this.seed * 31 + 11 | 0); }
  tap() { if (this.state === 'title' || this.state === 'over' && this.dead > .7) return this.start(); this.jump(); }
  jump() { if (this.state === 'run') this.buffer = .13; }
  move(d) { if (this.state === 'run') { const l = clamp(this.lane + d, 0, 2); if (l !== this.lane) { this.from = this.lane; this.lane = l; } } }
  down() { if (this.state !== 'run') return; if (this.ground) this.slide = .72; else { this.vy = -13; this.dive = true; } }
  puff(x, y, z, n, k) { for (let i = 0; i < n; i++) this.bits.push({ x: x + (Math.random() - .5) * .5, y: y + .05, z, vx: (Math.random() - .5) * 1.6, vy: .6 + Math.random() * 1.4, vz: k === 'spark' ? this.speed * .7 : 1, a: 0, k }); }
  end(how) { this.state = 'fall'; this.how = how; this.dead = 0; this.slide = 0; if (how === 'bonk') { this.vy = 5; this.ground = false; } }
  step(dt) {
    this.t += dt;
    for (const b of this.bits) { b.a += dt; b.x += b.vx * dt; b.y += b.vy * dt; b.z += b.vz * dt; if (b.k === 'bird') b.vy += 3 * dt; } this.bits = this.bits.filter(b => b.a < (b.k === 'bird' ? 2 : .5));
    if (this.state === 'title') return; if (this.state === 'over') { this.dead += dt; return; }
    if (this.state === 'fall') { this.dead += dt; this.vy -= 24 * dt; this.y += this.vy * dt; this.z += this.speed * (this.how === 'bonk' ? -.12 : .4) * dt; const f = this.how === 'bonk' ? this.floor(this.z, this.x) : null; if (f !== null && this.y < f) { this.y = f; this.vy = 0; } if (this.dead > .95) { this.state = 'over'; this.dead = 0; this.best = Math.max(this.best, this.score); } return; }
    this.speed = Math.min(15.5, 8.6 + this.z / 130); this.z += this.speed * dt; this.phase = (this.phase + dt * this.speed / 4) % 1; this.slide = Math.max(0, this.slide - dt); this.buffer = Math.max(0, this.buffer - dt); this.coyote = this.ground ? .08 : Math.max(0, this.coyote - dt);
    const X = lx(this.lane), ox = this.x; this.x += (X - this.x) * (1 - Math.exp(-dt * 13)); this.vx = (this.x - ox) / dt;
    if (this.buffer > 0 && (this.coyote > 0 || this.jumps < 2)) { const a = this.coyote > 0; this.vy = a ? 9 : 7.6; this.jumps = a ? 1 : 2; this.ground = false; this.coyote = this.buffer = 0; this.slide = 0; this.dive = false; this.puff(this.x, this.y, this.z, 4, 'dust'); }
    const fl = this.floor(this.z, this.x);
    if (this.ground) { if (fl === null || fl < this.y - .3) { this.ground = false; this.jumps = Math.max(1, this.jumps); } else if (fl > this.y + .5) return this.end('bonk'); else this.y = fl; }
    if (!this.ground) { const was = this.y; this.vy -= 26 * dt; this.y += this.vy * dt; if (fl !== null && this.y <= fl) { if (was < fl - .45) return this.end('bonk'); if (this.vy <= 0) { this.y = fl; this.vy = 0; this.ground = true; this.jumps = 0; this.puff(this.x, this.y, this.z, 5, 'dust'); if (this.dive) { this.slide = .5; this.dive = false; } } } }
    if (this.y < -3.2) return this.end('fell');
    for (const b of this.roofs) {
      if (b.z > this.z + 3 || b.z + b.l < this.z - 6) continue; const y = this.y - b.y;
      for (const o of b.rows) { const d = o.z - this.z; if (d > .85 || d < -.55) continue; if (o.wash) { if (!this.slide && y < 2 && y > -.5 && d < .6 && d > -.3) return this.end('bonk'); continue; } for (let l = 0; l < 3; l++) if (o.k[l] && Math.abs(this.x - lx(l)) < .74 && y < (o.k[l] === 'tall' ? 2.1 : .72)) return this.end('bonk'); }
      for (const f of b.fish) if (!f.gone && Math.abs(f.z - this.z) < .7 && Math.abs(f.x - this.x) < .7 && f.y > this.y - .3 && f.y < this.y + 1.4) { f.gone = true; this.fish++; this.bonus += 10; this.puff(f.x, f.y, f.z, 4, 'spark'); }
      for (const p of b.birds) if (!p.gone && p.z - this.z < 1.6 && Math.abs(p.x - this.x) < 1.1) { p.gone = true; this.bonus += 5; this.bits.push({ x: p.x, y: p.y + .1, z: p.z, vx: (Math.random() - .5) * 4, vy: 2.4 + Math.random() * 1.6, vz: this.speed * .8, a: 0, k: 'bird' }); }
    }
    this.more();
  }
  auto() { // plays by itself: for the pictures, and to check that runs can be survived
    if (this.state !== 'run') return; const v = this.speed, b = this.roof(this.z), cost = [0, 0, 0]; let act;
    const rows = this.roofs.flatMap(b => b.rows).filter(o => o.z - this.z > -.3 && o.z - this.z < v * 1.25), o = rows[0]; if (o && !o.wash) o.k.forEach((k, l) => { cost[l] = k === 'tall' ? 100 : k ? 4 : 0; });
    const n = this.roofs.find(b => b.z > this.z), edge = b ? b.z + b.l - this.z : 99; if ((!o || o.z > this.z + edge) && n && edge < v * .9) for (const p of n.planks) cost[p.lane] -= 3;
    let L = this.lane; for (let l = 0; l < 3; l++) if (cost[l] + Math.abs(l - this.lane) * .3 < cost[L] + Math.abs(L - this.lane) * .3) L = l;
    if (L !== this.lane && this.ground && Math.abs(this.x - lx(this.lane)) < .2 && (!o || o.z - this.z > v * .16)) this.move(Math.sign(L - this.lane));
    if (!this.ground) return; if (o && o.wash && o.z - this.z < v * .22 && !this.slide) return this.down(); if (o && !o.wash && o.k[this.lane] === 'pot' && o.z - this.z < v * .28 + .3) return this.jump();
    if (b && edge < v * .06 + .1 && !(n && n.planks.some(p => p.lane === this.lane))) this.jump();
  }
  pose() { const p = this.state === 'title' || this.state === 'over' ? { k: 'sit' } : this.slide > 0 ? { k: 'slide' } : !this.ground ? this.vy > 1 ? { k: 'up', tilt: .32 } : { k: 'down', tilt: -.18 } : { k: 'run' }; return { p: this.phase, t: this.t, lean: clamp(this.vx * .035, -.25, .25), ...p }; }
}
function playTo(want, seed) { for (let s = seed; s < seed + 40; s++) { const g = new Game(s); g.reset(s); for (let i = 0; i < 60 * 40 && g.state === 'run'; i++) { g.auto(); g.step(1 / 60); if (g.z > 25 && want(g)) return g; } } const g = new Game(seed); g.reset(seed); return g; }
const ahead = (g, f, a, b) => g.roofs.flatMap(r => r.rows).some(o => f(o) && o.z - g.z > a && o.z - g.z < b);
const MOMENTS = {
  run: g => g.ground && !g.slide && Math.abs(g.vx) < .1 && ahead(g, o => o.k.includes('tall') || o.k.includes('pot'), 3, 6) && g.roofs.flatMap(b => b.fish).filter(f => !f.gone && f.z > g.z + 1 && f.z < g.z + 9).length > 3,
  leap: g => !g.ground && Math.abs(g.vy) < 2 && !g.roof(g.z) && g.roofs.some(b => b.z > g.z && b.z < g.z + 3 && !b.planks.length),
  duck: g => g.slide > 0 && ahead(g, o => o.wash, .2, 1.1),
  birds: g => g.ground && !g.slide && g.bits.filter(b => b.k === 'bird' && b.a > .2 && b.a < .6 && b.z > g.z + .8).length > 2
};
