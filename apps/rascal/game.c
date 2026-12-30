#include "game.h"
#include <string.h>
APP_SLOW game_t G;

float rnd1(uint32_t *s)
{
    *s += 0x6D2B79F5;
    uint32_t t = *s;
    t = (t ^ t >> 15) * (1 | t);
    t = (t + (t ^ t >> 7) * (61 | t)) ^ t;
    return (float)((t ^ t >> 14) >> 8) * (1.f / 16777216);
}
static float R(void) { return rnd1(&G.r); }
int game_metres(void) { return (int)(G.far / 2); }
int game_score(void) { return game_metres() + G.bonus; }
#define SOAR 10.f // off a ramp: the speed upwards, and a softer pull down until the cat lands
#define SOAR_G 11.f
static float hard(float z) { return MAX(0, z) / (MAX(0, z) + 900); } // 0 at the start, half way after 450 metres, and it never stops growing towards 1
static float speed(float z) { return 8.6f + 13 * hard(z); }
static void fish(roof_t *b, float x, float y, float z) { if (b->nfish < FISH) b->fish[b->nfish++] = (thing_t){ x, y, z, false }; }
static void fill(roof_t *b, bool first)
{
    float z = b->z + (first ? 24 : 6 + speed(b->z) * .55f), end = b->z + b->l - 4 - speed(b->z) * (b->after == SHORT ? .25f : .75f);
    b->nrows = b->nfish = b->nbirds = 0;
    b->plank = false;
    while (z < end && b->nrows < ROWS) {
        const float h = hard(z), q = R(), all = mixf(.12f, .36f, h), wash = all + mixf(.2f, .3f, h), birds = wash + mixf(.26f, .03f, h);
        const int L = (int)(R() * 3);
        row_t o = { .z = z };
        if (q < all) { // jump: further on, only one of the three is low enough
            for (int i = 0; i < 3; i++) o.k[i] = i != L && R() < h * .9f ? TALL : POT;
        } else if (q < wash) { o.wash = true; o.s = (uint32_t)(R() * 1e6f); }
        else if (q < birds) for (int i = 0; i < 4 && b->nbirds < BIRDS; i++) b->bird[b->nbirds++] = (thing_t){ lane_x(L) + (R() - .5f) * .9f, b->y, z + i * .5f, false };
        else { o.k[L] = TALL; if (R() < mixf(.3f, 1, h)) o.k[(L + 1) % 3] = R() < mixf(.3f, .9f, h) ? TALL : POT; }
        b->row[b->nrows++] = o;
        int lane = -1, pot = L;
        for (int i = 2; i >= 0; i--) { if (!o.k[i]) lane = i; if (o.k[i] == POT) pot = i; }
        const bool hop = !o.wash && lane < 0;
        const int F = o.wash ? L : hop ? pot : lane;
        for (int i = -2; i < 3; i++) fish(b, lane_x(F), b->y + (hop ? 1.75f - i * i * .22f : .5f), z + i * 1.05f);
        z += speed(z) * mixf(1.2f, .62f, h) + 2 + R() * 3;
    }
}
static void more(void)
{
    while (G.nroofs > 1 && G.roof[0].z + G.roof[0].l < G.z - 8) memmove(G.roof, G.roof + 1, --G.nroofs * sizeof(roof_t));
    while (G.nroofs < ROOFS) {
        roof_t *l = &G.roof[G.nroofs - 1], *b = l + 1;
        if (l->z + l->l > G.z + 72) break;
        const float e = l->z + l->l, h = hard(e), v = speed(e), near = v * mixf(.24f + R() * .1f, .36f + R() * .12f, h);
        const int kind = l->after;
        const float gap = kind == SHORT ? near : v * (kind == RAMP ? 1.5f : 1.65f); // the long ones are too far for two jumps, which last 1.45 s at the most
        b->y = clampf(l->y + (R() - .5f) * (kind == SHORT ? 1.3f : .6f), -1, 1); b->z = e + gap; b->l = (24 + R() * 26) * MIN(1.8f, v / 8.6f); b->s = (uint32_t)(R() * 1e6f);
        b->from = e;
        const float q = R(), ramps = mixf(.24f, .32f, h);
        b->after = G.built < 2 ? PLANKS + G.built : q < ramps ? RAMP : q < ramps + mixf(.28f, .36f, h) ? PLANKS : SHORT; // a run begins with one of each
        G.built++;
        b->ramp = b->after == RAMP ? (int)(R() * 3) : -1;
        fill(b, false);
        const int L = (int)(R() * 3);
        b->crack_lane = -1; b->broke = -1;
        if (kind == RAMP) for (int i = 0; i < 8; i++) { const float t = .1f + i * .2f; fish(b, lane_x(l->ramp), l->y + RAMP_H + .5f + SOAR * t - SOAR_G / 2 * t * t, e + v * t); }
        else if (kind == PLANKS) {
            b->plank = true; b->plank_lane = L; b->crack_lane = (L + (R() < .5f ? 1 : 2)) % 3; b->pz0 = e - .3f; b->pz1 = b->z + .3f; b->pya = l->y; b->pyb = b->y;
            for (int i = 0; i < 4; i++) fish(b, lane_x(L), mixf(l->y, b->y, .35f + i * .15f) + .5f, e + gap * (.35f + i * .15f));
        } else for (int i = 0; i < 4; i++) fish(b, lane_x(L), mixf(l->y, b->y, i / 3.f) + 1.25f + (i == 1 || i == 2 ? .43f : 0), b->z - gap + gap * i / 3);
        G.nroofs++;
    }
    for (int k = 0; k < 2; k++) {
        house_t *S = G.side[k];
        while (G.nside[k] > 1 && S[0].z1 < G.z - 9) memmove(S, S + 1, --G.nside[k] * sizeof *S);
        float e = G.nside[k] ? S[G.nside[k] - 1].z1 : -10;
        while (e < G.z + 72 && G.nside[k] < SIDES_N) {
            const float l = 7 + R() * 8;
            const bool low = R() < .42f;
            house_t h = { e, e + l, low ? -2.2f + R() * 1.6f : 1.5f + R() * 5, 3.9f + R() * .7f, 0, 0 };
            h.s = (uint32_t)(R() * 1e6f); h.top = R();
            S[G.nside[k]++] = h;
            e += l + (R() < .3f ? 1.6f : 0);
        }
    }
    while (G.nstrings > 1 && G.string[0].z < G.z - 8) memmove(G.string, G.string + 1, --G.nstrings * sizeof(string_t));
    float s = G.nstrings ? G.string[G.nstrings - 1].z : 6;
    while (s < G.z + 60 && G.nstrings < STRINGS) { s += 15 + R() * 14; G.string[G.nstrings++] = (string_t){ s, 3.5f + R() * .8f, 3.5f + R() * .8f }; }
}
void game_reset(uint32_t seed)
{
    const bool im = G.immortal;
    memset(&G, 0, sizeof G);
    G.immortal = im;
    G.seed = seed; G.r = seed; G.dice = 77; G.lane = 1; G.ground = true; G.speed = 8.6f; G.state = RUN; G.fresh = true;
    G.roof[0].ramp = G.roof[0].crack_lane = -1; G.roof[0].from = -8; G.roof[0].z = -8; G.roof[0].l = 42; G.roof[0].s = 3;
    fill(&G.roof[0], true);
    G.nroofs = 1;
    more();
}
void game_start(void) { game_reset(G.seed * 31 + 11 + (uint32_t)(G.t * 60)); }
const roof_t *game_roof(float z) { for (int i = 0; i < G.nroofs; i++) if (z >= G.roof[i].z && z <= G.roof[i].z + G.roof[i].l) return &G.roof[i]; return 0; }
static bool on_ramp(const roof_t *b, float z, float x) { return b && b->ramp >= 0 && z > b->z + b->l - RAMP_L && fabs1(x - lane_x(b->ramp)) < .62f; }
bool game_floor(float z, float x, float *y)
{
    const roof_t *b = game_roof(z);
    if (b) { *y = b->y + (on_ramp(b, z, x) ? RAMP_H * (z - b->z - b->l + RAMP_L) / RAMP_L : 0); return true; }
    for (int i = 0; i < G.nroofs; i++) { b = &G.roof[i]; if (b->plank && z >= b->pz0 && z <= b->pz1 && (fabs1(x - lane_x(b->plank_lane)) < .62f || (b->broke < .12f && fabs1(x - lane_x(b->crack_lane)) < .62f))) { *y = mixf(b->pya, b->pyb, clampf((z - b->pz0) / (b->pz1 - b->pz0), 0, 1)); return true; } }
    return false;
}
void game_jump(void) { if (G.state == RUN) G.buffer = .13f; }
void game_move(int d) { if (G.state == RUN) { G.lane += d; if (G.lane < 0) G.lane = 0; if (G.lane > 2) G.lane = 2; } }
void game_down(void) { if (G.state != RUN) return; if (G.ground) G.slide = .72f; else if (!G.soar || game_roof(G.z)) { G.vy = -13; G.dive = true; } }
static bit_t *bit(void) { if (G.nbits == BITS) memmove(G.bit, G.bit + 1, --G.nbits * sizeof(bit_t)); return &G.bit[G.nbits++]; }
static void puff(float x, float y, float z, int n, int k)
{
    for (int i = 0; i < n; i++) { bit_t *b = bit(); *b = (bit_t){ x + (rnd1(&G.dice) - .5f) * .5f, y + .05f, z, (rnd1(&G.dice) - .5f) * 1.6f, .6f + rnd1(&G.dice) * 1.4f, k == SPARK ? G.speed * .7f : 1, 0, k }; }
}
static void end(bool bonk)
{
    if (G.immortal) { if (!bonk) { G.y = 1; G.vy = 0; G.soar = G.shaky = false; G.z += 1; } return; }
    G.state = FALL; G.bonk = bonk; G.dead = 0; G.slide = 0;
    if (bonk) { G.vy = 5; G.ground = false; G.heard.bonk = true; }
}
void game_step(float dt)
{
    G.t += dt;
    int n = 0;
    for (int i = 0; i < G.nbits; i++) { bit_t b = G.bit[i]; b.a += dt; b.x += b.vx * dt; b.y += b.vy * dt; b.z += b.vz * dt; if (b.k == BIRD) b.vy += 3 * dt; if (b.a < (b.k == BIRD ? 2 : .5f)) G.bit[n++] = b; }
    G.nbits = n;
    float f = 0;
    if (G.state == TITLE) return;
    if (G.state == OVER) { G.dead += dt; return; }
    if (G.state == FALL) {
        G.dead += dt; G.vy -= 24 * dt; G.y += G.vy * dt; G.z += G.speed * (G.bonk ? -.12f : .4f) * dt;
        if (G.bonk && game_floor(G.z, G.x, &f) && G.y < f) { G.y = f; G.vy = 0; }
        if (G.dead > .95f) { G.state = OVER; G.dead = 0; }
        return;
    }
    const float oz = G.z;
    G.speed = speed(G.z); G.z += G.speed * dt; G.far = G.z; G.phase += dt * G.speed / 4; G.phase -= (int)G.phase;
    G.slide = MAX(0, G.slide - dt); G.buffer = MAX(0, G.buffer - dt); G.coyote = G.ground && !G.shaky ? .08f : MAX(0, G.coyote - dt);
    const float ox = G.x;
    G.x += (lane_x(G.lane) - G.x) * MIN(1, dt * 13 / (1 + dt * 6.5f)); G.vx = (G.x - ox) / MAX(dt, .001f);
    for (int i = 0; i < G.nroofs; i++) { // the cracked plank holds for a moment, but gives no hold to jump from
        roof_t *b = &G.roof[i];
        if (b->crack_lane < 0) continue;
        if (b->broke >= 0) b->broke += dt;
        else if (G.ground && G.z > b->from && G.z < b->z && fabs1(G.x - lane_x(b->crack_lane)) < .62f) { b->broke = 0; G.shaky = true; G.jumps = 2; G.coyote = 0; G.heard.crack = true; puff(G.x, G.y, G.z + 1, 8, DUST); }
    }
    if (G.buffer > 0 && (G.coyote > 0 || G.jumps < 2)) {
        const bool a = G.coyote > 0;
        G.vy = a ? 9 : 7.6f; G.jumps = a ? 1 : 2; G.ground = false; G.coyote = G.buffer = G.slide = 0; G.dive = false; G.heard.jump = true;
        puff(G.x, G.y, G.z, 4, DUST);
    }
    for (int i = 0; i < G.nroofs; i++) { // over the end of a ramp, running or in a jump
        const roof_t *b = &G.roof[i];
        const float e = b->z + b->l;
        if (b->ramp < 0 || oz >= e || G.z < e || fabs1(G.x - lane_x(b->ramp)) > .75f || G.y - b->y > 2.6f) continue;
        G.y = MAX(G.y, b->y + RAMP_H); G.vy = SOAR; G.soar = true; G.jumps = 2; G.ground = G.dive = false; G.coyote = G.slide = 0; G.heard.jump = true;
        puff(G.x, G.y, G.z, 6, SPARK);
    }
    const float step = on_ramp(game_roof(G.z), G.z, G.x) ? 1 : .45f; // it may get onto a ramp from the side
    const bool on = game_floor(G.z, G.x, &f);
    if (G.ground) {
        if (!on || f < G.y - .3f) { G.ground = false; G.jumps = MAX(1, G.jumps); }
        else if (f > G.y + step + .05f && !G.immortal) { end(true); return; }
        else G.y = f;
    }
    if (!G.ground) {
        const float was = G.y;
        G.vy -= (G.soar ? SOAR_G : 26) * dt; G.y += G.vy * dt;
        if (on && G.y <= f) {
            if (was < f - step && !G.immortal) { end(true); return; }
            if (G.vy <= 0) { G.y = f; G.vy = 0; G.ground = true; G.soar = G.shaky = false; G.jumps = 0; G.heard.land = true; puff(G.x, G.y, G.z, 5, DUST); if (G.dive) { G.slide = .5f; G.dive = false; } }
        }
    }
    if (G.y < -3.2f) { end(false); return; }
    for (int i = 0; i < G.nroofs; i++) {
        roof_t *b = &G.roof[i];
        if (b->from > G.z + 6 || b->z + b->l < G.z - 6) continue;
        const float y = G.y - b->y;
        for (int j = 0; j < b->nrows && !G.immortal; j++) {
            const row_t *o = &b->row[j];
            const float d = o->z - G.z;
            if (d > .85f || d < -.55f) continue;
            if (o->wash) { if (G.slide <= 0 && y < 2 && y > -.5f && d < .6f && d > -.3f) { end(true); return; } continue; }
            for (int l = 0; l < 3; l++) if (o->k[l] && fabs1(G.x - lane_x(l)) < .74f && y < (o->k[l] == TALL ? 2.1f : .72f)) { end(true); return; }
        }
        for (int j = 0; j < b->nfish; j++) { thing_t *q = &b->fish[j]; if (!q->gone && fabs1(q->z - G.z) < .7f && fabs1(q->x - G.x) < .7f && q->y > G.y - .3f && q->y < G.y + 1.4f) { q->gone = true; G.fish++; G.bonus += 10; G.heard.fish = true; puff(q->x, q->y, q->z, 4, SPARK); } }
        for (int j = 0; j < b->nbirds; j++) { thing_t *q = &b->bird[j]; if (!q->gone && q->z - G.z < 1.6f && fabs1(q->x - G.x) < 1.1f) { q->gone = true; G.bonus += 5; *bit() = (bit_t){ q->x, q->y + .1f, q->z, (rnd1(&G.dice) - .5f) * 4, 2.4f + rnd1(&G.dice) * 1.6f, G.speed * .8f, 0, BIRD }; } }
    }
    more();
}
void game_auto(void)
{
    if (G.state != RUN) return;
    const float v = G.speed;
    const roof_t *b = game_roof(G.z), *next = 0;
    const row_t *o = 0;
    float cost[3] = { 0 };
    for (int i = 0; i < G.nroofs; i++) {
        if (!next && G.roof[i].z > G.z) next = &G.roof[i];
        for (int j = 0; j < G.roof[i].nrows && !o; j++) { const float d = G.roof[i].row[j].z - G.z; if (d > -.3f && d < v * 1.25f) o = &G.roof[i].row[j]; }
    }
    if (o && !o->wash) for (int l = 0; l < 3; l++) cost[l] = o->k[l] == TALL ? 100 : o->k[l] ? 4 : 0;
    const float edge = b ? b->z + b->l - G.z : 99;
    if (!b && G.ground) return; // on a plank
    const int way = !b || !next ? -1 : b->after == RAMP ? b->ramp : b->after == PLANKS ? next->plank_lane : -1; // the only lane that gets across
    if (way >= 0 && !(o && o->z < b->z + b->l)) for (int l = 0; l < 3; l++) cost[l] = l == way ? 0 : 50;
    int L = G.lane;
    for (int l = 0; l < 3; l++) if (cost[l] + (l > G.lane ? l - G.lane : G.lane - l) * .3f < cost[L] + (L > G.lane ? L - G.lane : G.lane - L) * .3f) L = l;
    if (L != G.lane && G.ground && fabs1(G.x - lane_x(G.lane)) < .2f && (!o || o->z - G.z > v * .16f)) game_move(L > G.lane ? 1 : -1);
    if (!G.ground) return;
    if (o && o->wash && o->z - G.z < v * .22f && G.slide <= 0) { game_down(); return; }
    if (o && !o->wash && o->k[G.lane] == POT && o->z - G.z < v * .28f + .3f) { game_jump(); return; }
    if (b && edge < v * .06f + .1f && G.lane != way) game_jump();
}
