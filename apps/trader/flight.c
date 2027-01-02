#include <math.h>
#include "art.h"
#include "flight.h"
#define LEN(a) (int)(sizeof(a) / sizeof *(a))
#define CX (SCR_W / 2)
#define CY 212
#define LENS 330.f
#define SHIP_Z 3.4f
#define WIDE 1.75f
#define TALL 1.95f
flight_t F;
typedef struct { float x, y, z, size, turn, spin; int kind; bool used; } rock_t;
typedef struct { float x, y, z; bool used; } can_t;
typedef struct { float x, y, z, vx, vy, vz, life; bool mine; } bolt_t;
typedef struct { float x, y, z, vx, vy, life, all, r; uint32_t rgb; } spark_t;
static rock_t rock[26];
static can_t can[4];
static bolt_t bolt[16];
static spark_t spark[28];
static v3_t star[54];
static float x, y, vx, vy, px, py, restx, resty, camx, camy, next_rock, next_can, next_shot, foe_shot, shake, flash, foex, foey, foez, safe, boost;
static bool rested;
static uint32_t seed = 1;
static float rnd(void) { seed = seed * 1664525 + 1013904223; return (seed >> 8) / 16777216.f; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

void flight_start(int kind, int to, int foe)
{
    memset(&F, 0, sizeof F);
    memset(rock, 0, sizeof rock); memset(can, 0, sizeof can); memset(bolt, 0, sizeof bolt); memset(spark, 0, sizeof spark);
    F.kind = kind; F.to = to; F.foe = foe; F.foe_left = 1;
    F.last = kind == TRIP ? 13 : kind == CHASE ? 11 : 30;
    seed = S.day * 977 + S.seed * 31 + to + kind * 7 + 1;
    for (int i = 0; i < LEN(star); i++) star[i] = (v3_t){ (rnd() - .5f) * 26, (rnd() - .5f) * 30, 2 + rnd() * 38 };
    x = vx = vy = px = camx = camy = shake = flash = boost = 0; y = .6f; py = .6f;
    next_rock = .8f; next_can = 1.6f; next_shot = .5f; foe_shot = 2; safe = 0;
    foex = 0; foey = -.5f; foez = 40; rested = false;
}
void flight_steer(float dx, float dy) { px = clampf(px + dx * .0155f, -WIDE, WIDE); py = clampf(py + dy * .0155f, -TALL, TALL); }
static void burst(float X, float Y, float Z, int n, uint32_t rgb, float size)
{
    for (int i = 0; i < LEN(spark) && n; i++) if (spark[i].life <= 0) { const float l = .35f + rnd() * .5f; spark[i] = (spark_t){ X, Y, Z, (rnd() - .5f) * 5, (rnd() - .5f) * 5, l, l, size * (.5f + rnd()), rgb }; n--; }
}
static void struck(int n)
{
    if (safe > 0 || F.dead) return;
    safe = .7f; shake = 1; flash = 1; F.hits++; F.heard.hit = true;
    burst(x, y, SHIP_Z - .2f, 8, 0xffa040, .5f);
    if (F.kind == CHASE) F.lost += lose_cargo(1 + cargo_count() / 12);
    if (hurt(n)) { F.dead = true; F.last = F.t + 1.4f; F.heard.boom = true; burst(x, y, SHIP_Z, 20, 0xff7030, 1.1f); }
}
static void shoot(bool mine, float X, float Y, float Z, float tx, float ty, float tz, float speed)
{
    for (int i = 0; i < LEN(bolt); i++) if (bolt[i].life <= 0) { const float k = speed / fabsf(tz - Z); bolt[i] = (bolt_t){ X, Y, Z, (tx - X) * k, (ty - Y) * k, tz > Z ? speed : -speed, 1.6f, mine }; return; }
}
void flight_step(float dt, float tx, float ty)
{
    if (F.over) return;
    memset(&F.heard, 0, sizeof F.heard);
    F.t += dt;
    if (!rested) { restx = tx; resty = ty; rested = true; } // however the board is held at the start is straight ahead
    const float ease = clampf(F.t / 1.2f, 0, 1), left = F.last - F.t, calm = F.kind == FIGHT ? .3f : 1;
    const float speed = (F.kind == CHASE ? 25 : 17) * (.35f + .65f * ease) * (F.kind != FIGHT && left < 1.5f && !F.dead ? clampf(left / 1.5f, .25f, 1) : 1);
    boost = speed;
    // steering
    const float wx = clampf(px + (tx - restx) * 3.4f, -WIDE, WIDE), wy = clampf(py + (ty - resty) * 3.4f, -TALL, TALL), k = clampf(dt * 11, 0, 1);
    const float ox = x, oy = y;
    if (!F.dead) { x += (wx - x) * k; y += (wy - y) * k; }
    if (dt > 0) { vx += ((x - ox) / dt - vx) * clampf(dt * 9, 0, 1); vy += ((y - oy) / dt - vy) * clampf(dt * 9, 0, 1); }
    camx += (x * .62f - camx) * clampf(dt * 5, 0, 1); camy += (y * .55f - camy) * clampf(dt * 5, 0, 1);
    safe -= dt; shake -= dt * 2.4f; flash -= dt * 3;
    for (int i = 0; i < LEN(star); i++) { star[i].z -= speed * 1.5f * dt; if (star[i].z < 1.2f) star[i] = (v3_t){ camx + (rnd() - .5f) * 26, camy + (rnd() - .5f) * 30, 38 + rnd() * 3 }; }
    // rocks
    next_rock -= dt * calm;
    if (next_rock < 0 && left > 3.2f) {
        next_rock = (F.kind == CHASE ? .24f : .5f - clampf(S.day, 0, 50) * .004f) * (.6f + .8f * rnd());
        for (int i = 0; i < LEN(rock); i++) if (!rock[i].used) {
            const bool aimed = rnd() < .4f;
            rock[i] = (rock_t){ aimed ? x + rnd() * .6f - .3f : (rnd() - .5f) * 5.2f, aimed ? y + rnd() * .6f - .3f : (rnd() - .5f) * 5.6f, 44, .42f + rnd() * rnd() * .75f, rnd(), (rnd() - .5f) * .9f, rnd() < .5f, true };
            break;
        }
    }
    for (int i = 0; i < LEN(rock); i++) {
        rock_t *r = &rock[i];
        if (!r->used) continue;
        const float oz = r->z;
        r->z -= speed * dt; r->turn += r->spin * dt;
        if (oz > SHIP_Z && r->z <= SHIP_Z + .01f && hypotf((r->x - x) * .9f, r->y - y) < r->size * .8f + .3f) struck(9 + (int)(r->size * 12));
        if (r->z < 2.1f) r->used = false; // closer than this it would only be a blur
    }
    // canisters
    next_can -= dt;
    if (F.kind == TRIP && next_can < 0 && left > 3) { next_can = 1.5f + rnd() * 1.1f; for (int i = 0; i < LEN(can); i++) if (!can[i].used) { can[i] = (can_t){ (rnd() - .5f) * 3, (rnd() - .5f) * 3.2f, 40, true }; break; } }
    for (int i = 0; i < LEN(can); i++) {
        can_t *c = &can[i];
        if (!c->used) continue;
        const float oz = c->z;
        c->z -= speed * .85f * dt;
        if (oz > SHIP_Z && c->z <= SHIP_Z + .01f && hypotf(c->x - x, c->y - y) < .85f && !F.dead) { c->used = false; F.found += 8 + S.day * 2 / 3 + (int)(rnd() * 12); F.heard.catch_ = true; burst(c->x, c->y, SHIP_Z, 6, 0x50ffc0, .4f); }
        if (c->z < .5f) c->used = false;
    }
    // the other ship
    if (F.kind == FIGHT && !F.beaten && !F.dead) {
        foez += (15 - foez) * clampf(dt * 1.6f, 0, 1);
        const float T = F.t, gx = 1.35f * sinf(T * .83f) + .45f * sinf(T * 1.9f + 1), gy = 1.15f * sinf(T * .61f + 2) + .4f * sinf(T * 1.6f);
        foex += (gx - foex) * clampf(dt * 3, 0, 1); foey += (gy - foey) * clampf(dt * 3, 0, 1);
        next_shot -= dt; foe_shot -= dt;
        if (next_shot < 0 && foez < 18) { // the guns fire by themselves. They find the target if it is roughly ahead
            static int side;
            next_shot = .24f; side = !side;
            const bool on = hypotf(foex - x, foey - y) < .62f;
            shoot(true, x + (side ? .33f : -.33f), y, SHIP_Z + .5f, on ? foex : x, on ? foey : y, foez, 46);
            F.heard.shot = true;
        }
        if (foe_shot < 0 && foez < 18) { foe_shot = 1.15f - clampf(S.day, 0, 50) * .008f; shoot(false, foex, foey, foez - 1, x + vx * .3f, y + vy * .3f, SHIP_Z, 23); }
        if (left < .5f) { F.over = true; return; } // it gave up
    }
    for (int i = 0; i < LEN(bolt); i++) {
        bolt_t *b = &bolt[i];
        if (b->life <= 0) continue;
        const float oz = b->z;
        b->x += b->vx * dt; b->y += b->vy * dt; b->z += b->vz * dt; b->life -= dt;
        if (b->mine) {
            if (!F.beaten && oz < foez && b->z >= foez && hypotf(b->x - foex, b->y - foey) < .6f) {
                static const float HIT[LEVELS] = { .042f, .062f, .09f, .13f };
                b->life = 0; F.foe_left -= HIT[part(GUNS)]; burst(b->x, b->y, foez - .4f, 2, 0xffd080, .5f);
                if (F.foe_left <= 0) { F.foe_left = 0; F.beaten = true; F.last = F.t + 1.6f; F.heard.boom = true; burst(foex, foey, foez, 18, 0xff8030, 2.2f); }
            }
        } else if (oz > SHIP_Z && b->z <= SHIP_Z && hypotf(b->x - x, b->y - y) < .46f) { b->life = 0; struck(11); }
    }
    if (F.kind == CHASE && !F.dead) { foe_shot -= dt; if (foe_shot < 0 && left > 1.5f) { foe_shot = .8f; shoot(false, x + (rnd() - .5f) * 1.6f, y + .6f, .8f, x + (rnd() - .5f) * 2.4f, y + (rnd() - .5f) * 2, 20, 40); } } // it shoots past from behind
    for (int i = 0; i < LEN(spark); i++) if (spark[i].life > 0) { spark[i].x += spark[i].vx * dt; spark[i].y += spark[i].vy * dt; spark[i].life -= dt; }
    if (F.t >= F.last) F.over = true;
}
static bool at(float X, float Y, float Z, float *sx, float *sy, float *k)
{
    if (Z < .3f) return false;
    *k = LENS / Z;
    const float j = shake > 0 ? shake * shake * 7 : 0;
    *sx = CX + (X - camx) * *k + j * sinf(F.t * 71); *sy = CY + (Y - camy) * *k + j * sinf(F.t * 57 + 1);
    return *sx > -400 && *sx < SCR_W + 400 && *sy > -400 && *sy < SCR_H + 400;
}
void flight_draw(void)
{
    float sx, sy, k, ex, ey, e;
    const float left = F.last - F.t;
    for (int i = 0; i < LEN(star); i++) { // longer the faster it goes
        const v3_t *s = &star[i];
        if (!at(s->x, s->y, s->z, &sx, &sy, &k) || !at(s->x, s->y, s->z + boost * .085f, &ex, &ey, &e)) continue;
        art_line(ex, ey, sx, sy, s->z < 9 ? 2.2f : 1.4f, i & 3 ? 0xbcd0ff : WORLD[F.to].tint, clampf(1.25f - s->z / 32, 0, .9f));
    }
    if (F.kind != FIGHT) { // the world ahead comes closer
        const float q = clampf(F.t / F.last, 0, 1), r = 5 + 22 * q * q + (left < 2 && !F.dead ? 60 * (1 - left / 2) * (1 - left / 2) : 0);
        art_ball(F.to, CX - camx * 9, 150 - camy * 9, r, F.t * .01f, -.6f, -.35f, true);
    }
    // from far to near
    bool drawn[LEN(rock)] = { 0 }, ship = F.dead;
    for (int n = 0; n <= LEN(rock); n++) {
        int b = -1;
        for (int i = 0; i < LEN(rock); i++) if (rock[i].used && !drawn[i] && (b < 0 || rock[i].z > rock[b].z)) b = i;
        if (!ship && (b < 0 || rock[b].z < SHIP_Z)) {
            ship = true;
            for (int i = 0; i < LEN(can); i++) if (can[i].used && at(can[i].x, can[i].y, can[i].z, &sx, &sy, &k)) { const float l = clampf(1.4f - can[i].z / 34, 0, 1), p = .85f + .15f * sinf(F.t * 9 + i); art_glow(sx, sy, k * .75f * p, 0x20c890, .8f * l); art_glow(sx, sy, k * .28f, 0xd8ffee, l); }
            if (F.kind == FIGHT && !F.beaten && at(foex, foey, foez, &sx, &sy, &k)) { // drawn in few pixels, so lights and lines do for it
                const float w = k * .95f, roll = cosf(F.t * .83f) * .5f, c = cosf(roll) * w, s = sinf(roll) * w; const uint32_t rgb = F.foe == COP ? 0x5a9cff : 0xff4048;
                art_line(sx, sy, sx - c, sy - s, w * .16f, 0xcfc4d8, 1); art_line(sx, sy, sx + c, sy + s, w * .16f, 0xcfc4d8, 1);
                art_line(sx - c + s * .4f, sy - s - c * .4f, sx - c - s * .4f, sy - s + c * .4f, w * .13f, rgb, 1); art_line(sx + c + s * .4f, sy + s - c * .4f, sx + c - s * .4f, sy + s + c * .4f, w * .13f, rgb, 1);
                art_glow(sx, sy, w * .5f, 0xffffff, 1); art_glow(sx, sy, w * 1.1f, rgb, .8f);
            }
            for (int i = 0; i < LEN(bolt); i++) if (bolt[i].life > 0) { const bolt_t *p = &bolt[i]; if (at(p->x, p->y, p->z, &sx, &sy, &k) && at(p->x - p->vx * .03f, p->y - p->vy * .03f, p->z - p->vz * .03f, &ex, &ey, &e)) { const float w = clampf(k * .07f, 2, 9); art_line(ex, ey, sx, sy, w, p->mine ? 0x70e0ff : 0xff5038, 1); if (!p->mine) art_glow(sx, sy, w * 3, 0xff6040, .8f); } }
            if (at(x, y, SHIP_Z, &sx, &sy, &k) && !(safe > 0 && (int)(F.t * 16) & 1)) art_ship(TRADER, sx, sy, 104, clampf(vx * .13f, -.7f, .7f), .2f + clampf(-vy * .07f, -.35f, .35f) + (y - camy) * .08f, clampf(vx * .05f, -.3f, .3f) + (x - camx) * -.1f, .75f + .2f * sinf(F.t * 43) + (F.kind == CHASE ? .25f : 0));
            if (F.kind == FIGHT && !F.beaten && at(x, y, 15, &sx, &sy, &k)) { const bool on = hypotf(foex - x, foey - y) < .62f; const uint32_t c = on ? 0x70ffb0 : 0x8090b0; for (int i = 0; i < 4; i++) { const float u = i & 1 ? 1 : -1, v = i & 2 ? 1 : -1; art_line(sx + u * 11, sy + v * 17, sx + u * 17, sy + v * 17, 1.5f, c, 1); art_line(sx + u * 17, sy + v * 11, sx + u * 17, sy + v * 17, 1.5f, c, 1); } }
        }
        if (b < 0) break;
        drawn[b] = true;
        const rock_t *r = &rock[b];
        if (at(r->x, r->y, r->z, &sx, &sy, &k)) art_rock(r->kind, r->turn, sx, sy, k * r->size * 1.15f, clampf(1.25f - r->z / 42, .12f, 1));
    }
    for (int i = 0; i < LEN(spark); i++) if (spark[i].life > 0 && at(spark[i].x, spark[i].y, spark[i].z, &sx, &sy, &k)) { const float l = spark[i].life / spark[i].all; art_glow(sx, sy, k * spark[i].r * (1.3f - l * .6f), spark[i].rgb, l * 1.2f); }
}
