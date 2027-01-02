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
pirate_t P;
const char *const STRETCH[STRETCHES + 1] = { "Open space", "Rock walls", "Lost cargo", "Speed gates", "Comet shower", "Solar storm", "Old minefield", "Giants", "Laser nets", "Follow the rings in" };
enum { STONE, COMET, MINE, GATE, NET, RING };
#define DOCK_TIME 8.5f // before the end, when it goes to a starbase
typedef struct { float x, y, z, size, turn, spin, vx, vy; uint8_t what, kind; bool used; } obj_t;
typedef struct { float x, y, z; bool used; } can_t;
typedef struct { float x, y, z, vx, vy, vz, life; bool mine; } bolt_t;
typedef struct { float x, y, z, vx, vy, life, all, r; uint32_t rgb; } spark_t;
static APP_SLOW obj_t obj[40];
static can_t can[8];
static APP_SLOW bolt_t bolt[18];
static APP_SLOW spark_t spark[28];
static APP_SLOW v3_t star[54];
static float x, y, vx, vy, px, py, restx, resty, camx, camy, next_rock, next_can, next_thing, next_shot, foe_shot, shake, flash, foex, foey, foez, safe, boost, rush;
static float wayx, wayy, goalx, goaly, goal_in, windx, windy;   // a way through that is always left open, and the wind of a storm
static struct { int what, world; float side, y, size; } sight;  // something large to fly past
static uint32_t stone;                                          // colour of the rocks here
static int burst_left, chain;
static bool rested;
static uint32_t seed = 1;
static float rnd(void) { seed = seed * 1664525 + 1013904223; return (seed >> 8) / 16777216.f; }
static int pick(int n) { return (int)(rnd() * n) % n; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

void pirate_make(uint32_t luck)
{
    static const char *const A[] = { "Red", "Mad", "Old", "Iron", "Lucky", "Grim", "Silent", "Crooked", "Captain", "Black", "Dusty", "Twitchy" };
    static const char *const B[] = { "Vex", "Moira", "Krill", "Jax", "Orla", "Bones", "Zane", "Nix", "Petra", "Rook", "Sable", "Finch" };
    seed = luck | 1; rnd(); rnd();
    strcpy(P.name, A[pick(12)]); strcat(P.name, " "); strcat(P.name, B[pick(12)]);
    P.look = (uint32_t)(rnd() * 16777216.f);
    P.tough = .85f + rnd() * .5f + trouble() * .008f; P.wild = .75f + rnd() * .6f; P.pace = .8f + rnd() * .5f; P.guns = pick(3);
}
static void plan(void) // three to five different parts, harder ones more often as time goes by
{
    float sum = 0, len[6];
    uint32_t had = 0;
    const bool race = F.kind == RACE;
    F.nplan = 3 + pick(3);
    for (int i = 0; i < F.nplan; i++) {
        int k, tries = 0;
        do k = race ? (int[]){ WALLS, GATES, NETS, DRIFT, MINES, COMETS }[pick(6)] : F.kind == CHASE ? (int[]){ DRIFT, WALLS, COMETS, NETS, MINES }[pick(5)] : pick(STRETCHES);
        while ((had >> k & 1 && ++tries < 30) || (S.day < 3 && (k == NETS || k == MINES || k == STORM))); // there may be fewer kinds than parts, then one comes twice
        had |= 1u << k; F.plan[i] = k;
        sum += len[i] = .8f + rnd() * .5f;
    }
    const bool docks = F.kind == TRIP && is_base(F.to);
    if (docks) F.plan[F.nplan++] = DOCKING;
    F.last = F.kind == CHASE ? 11 + rnd() * 2 : 3.3f * sum + 2 + rnd() + (docks ? DOCK_TIME - 2 : 0);
}
void flight_start(int kind, int to, int foe, uint32_t luck)
{
    memset(&F, 0, sizeof F);
    memset(obj, 0, sizeof obj); memset(can, 0, sizeof can); memset(bolt, 0, sizeof bolt); memset(spark, 0, sizeof spark);
    F.kind = kind; F.to = to; F.foe = foe; F.foe_left = 1;
    seed = (luck ^ (uint32_t)(S.day * 977 + to * 131 + kind * 7)) | 1; rnd(); rnd();
    if (kind == FIGHT) F.last = 32; else plan();
    static const uint32_t DUST[] = { 0xff7a45, 0x6fdc8c, 0x5a9cff, 0xb070ff, 0xff6fb0, 0xffc060, 0x40d8d0, 0xff4a50, 0x8a90a8 }, STONES[] = { 0xecd6c8, 0xe0a878, 0xb8dcf0, 0xc8a8e0, 0xa8b0b8, 0xd89080, 0xb8d0a0 };
    F.tint[0] = DUST[pick(9)]; do F.tint[1] = DUST[pick(9)]; while (F.tint[1] == F.tint[0]);
    F.sky = pick(64);
    stone = STONES[pick(7)];
    sight.what = pick(4); sight.side = rnd() < .5f ? -1 : 1; sight.y = 60 + rnd() * 230; sight.size = .6f + rnd();
    do sight.world = pick(worlds); while (sight.world == to || sight.world == S.world);
    for (int i = 0; i < LEN(star); i++) star[i] = (v3_t){ (rnd() - .5f) * 26, (rnd() - .5f) * 30, 2 + rnd() * 38 };
    x = vx = vy = px = camx = camy = shake = flash = boost = rush = wayx = windx = windy = goal_in = goalx = 0; y = py = wayy = goaly = .6f;
    next_rock = .6f; next_can = 1.4f; next_thing = .5f; next_shot = .5f; foe_shot = 2; safe = 0; burst_left = chain = 0;
    foex = 0; foey = -.5f; foez = 40; rested = false;
    if (kind == TRIP && rnd() < .55f) F.event_at = (is_base(to) ? F.last - DOCK_TIME + 2 : F.last) * (.3f + rnd() * .35f);
}
void flight_resume(void) { rested = false; safe = 1; px = x; py = y; }
void flight_steer(float dx, float dy) { px = clampf(px + dx * .0155f, -WIDE, WIDE); py = clampf(py + dy * .0155f, -TALL, TALL); }
static void burst(float X, float Y, float Z, int n, uint32_t rgb, float size)
{
    for (int i = 0; i < LEN(spark) && n; i++) if (spark[i].life <= 0) { const float l = .35f + rnd() * .5f; spark[i] = (spark_t){ X, Y, Z, (rnd() - .5f) * 5, (rnd() - .5f) * 5, l, l, size * (.5f + rnd()), rgb }; n--; }
}
static void struck(int n)
{
    if (safe > 0 || F.dead) return;
    safe = .7f; shake = 1; flash = 1; F.hits++; F.heard.hit = true; chain = 0;
    burst(x, y, SHIP_Z - .2f, 8, 0xffa040, .5f);
    if (F.kind == CHASE) F.lost += lose_cargo(1 + cargo_count() / 12);
    if (hurt(n)) { F.dead = true; F.last = F.t + 1.4f; F.heard.boom = true; burst(x, y, SHIP_Z, 20, 0xff7030, 1.1f); }
}
static void shoot(bool mine, float X, float Y, float Z, float tx, float ty, float tz, float speed)
{
    for (int i = 0; i < LEN(bolt); i++) if (bolt[i].life <= 0) { const float k = speed / fabsf(tz - Z); bolt[i] = (bolt_t){ X, Y, Z, (tx - X) * k, (ty - Y) * k, tz > Z ? speed : -speed, 1.6f, mine }; return; }
}
/* ---------- what comes: everything starts far away and arrives about two seconds later ---------- */
#define FAR 44.f
static obj_t *new_obj(int what, float X, float Y, float size)
{
    for (int i = 0; i < LEN(obj); i++) if (!obj[i].used) { obj[i] = (obj_t){ X, Y, FAR, size, rnd(), (rnd() - .5f) * .9f, 0, 0, what, rnd() < .5f, true }; return &obj[i]; }
    return 0;
}
static void stone_at(float X, float Y, float size) // never into the open way
{
    float dx = X - wayx, dy = Y - wayy, d = hypotf(dx, dy);
    const float need = size * .8f + .72f;
    if (d < need) { if (d < .05f) dx = 1, dy = 0, d = 1; X = wayx + dx / d * need; Y = wayy + dy / d * need; }
    new_obj(STONE, X, Y, size);
}
static void new_can(float X, float Y) { for (int i = 0; i < LEN(can); i++) if (!can[i].used) { can[i] = (can_t){ clampf(X, -WIDE, WIDE), clampf(Y, -TALL, TALL), FAR, true }; return; } }
static void comes(float dt, float speed)
{
    const float hard = clampf(clampf(trouble() / 50.f, 0, 1.3f) + (F.kind == CHASE ? .8f : F.kind == RACE ? .5f : 0), 0, 1.8f), pace = 17 / speed;
    // the open way wanders about, never faster than any ship can follow
    goal_in -= dt;
    if (goal_in < 0) { goal_in = .8f + rnd() * 1.2f; goalx = (rnd() - .5f) * 2.9f; goaly = (rnd() - .5f) * 3.1f; }
    const float gx = goalx - wayx, gy = goaly - wayy, gd = hypotf(gx, gy), go = (F.plan[F.part] == DOCKING ? 1.8f : 1.25f) * dt;
    if (gd > go) { wayx += gx / gd * go; wayy += gy / gd * go; }
    const bool docks = F.plan[F.nplan - 1] == DOCKING;
    const float each = docks ? (F.last - DOCK_TIME) / (F.nplan - 1) : F.last / F.nplan; // the part that things belong to when they arrive
    const int was = F.part;
    F.part = (int)clampf(F.t / each, 0, F.nplan - 1);
    if (F.part != was) { F.part_since = F.t; next_thing = .2f; }
    const int k = F.plan[F.part];
    windx += ((k == STORM ? 1.0f * sinf(F.t * 1.9f + F.sky) + .5f * sinf(F.t * 4.3f) : 0) - windx) * clampf(dt * 3, 0, 1); windy += ((k == STORM ? .6f * sinf(F.t * 1.4f + 2) : 0) - windy) * clampf(dt * 3, 0, 1);
    next_rock -= dt; next_can -= dt; next_thing -= dt;
    const float often = k == DRIFT ? .36f : k == STORM ? .6f : k == TRAIL || k == GIANTS ? .8f : k == COMETS ? 1.1f : 0;
    if (often > 0 && next_rock < 0) {
        next_rock = often * (.6f + .8f * rnd()) * (1 - .4f * hard) * pace;
        const bool aimed = rnd() < .3f;
        stone_at(aimed ? x + rnd() * .6f - .3f : (rnd() - .5f) * 5.2f, aimed ? y + rnd() * .6f - .3f : (rnd() - .5f) * 5.6f, .42f + rnd() * rnd() * .75f);
    }
    if (next_can < 0 && k != DOCKING) { next_can = (k == TRAIL ? .34f : 1.5f + rnd()) * pace; const float off = k == TRAIL ? 0 : 1.2f; new_can(wayx + (rnd() - .5f) * off, wayy + (rnd() - .5f) * off); }
    if (next_thing >= 0) return;
    switch (k) {
    case WALLS: // a whole layer of rocks with a hole, round or in a row
        next_thing = (1.35f - .3f * hard) * pace;
        if (rnd() < .5f) for (int i = 0; i < 9; i++) { const float a = (i + rnd() * .4f) * .698f, r = 1.45f + rnd() * .5f; stone_at(wayx + cosf(a) * r, wayy + sinf(a) * r, .55f + rnd() * .3f); }
        else { const bool up = rnd() < .5f; for (int i = -3; i < 4; i++) for (int s = -1; s < 2; s += 2) { const float u = i * .85f, v = s * (1.25f + rnd() * .3f); if (up) stone_at(wayx + v, wayy + u, .6f); else stone_at(wayx + u, wayy + v, .6f); } }
        break;
    case DOCKING: next_thing = .52f * pace; if (new_obj(RING, clampf(wayx, -1.3f, 1.3f), clampf(wayy, -1.5f, 1.5f), .6f)) F.rings++; break;
    case GATES: next_thing = .95f * pace; new_obj(GATE, clampf(wayx, -1.3f, 1.3f), clampf(wayy, -1.5f, 1.5f), .95f); break;
    case COMETS: { // they cross from one side and are where they should be when they arrive
        next_thing = (.42f - .12f * hard) * pace;
        const float X = (rnd() - .5f) * 3.6f, Y = (rnd() - .5f) * 3.8f, v = (rnd() < .5f ? -1 : 1) * (2 + rnd() * 2), w = (rnd() - .5f) * 2, T = (FAR - SHIP_Z) / (speed * 1.25f);
        if (hypotf(X - wayx, Y - wayy) < 1.0f) break;
        obj_t *o = new_obj(COMET, X - v * T, Y - w * T, .34f + rnd() * .2f);
        if (o) o->vx = v, o->vy = w;
        break; }
    case MINES: { next_thing = (.36f - .1f * hard) * pace; const float X = (rnd() - .5f) * 4, Y = (rnd() - .5f) * 4.2f; if (hypotf(X - wayx, Y - wayy) > 1.05f) new_obj(MINE, X, Y, .32f); break; }
    case GIANTS: { next_thing = 1.1f * pace; const float s = 1.3f + rnd() * .8f, a = rnd() * 6.28f; stone_at(wayx + cosf(a) * (s + .4f), wayy + sinf(a) * (s + .4f), s); break; }
    case NETS: { next_thing = (1.25f - .25f * hard) * pace; const float a = rnd() * 3.14f; obj_t *o = new_obj(NET, wayx - sinf(a) * .95f, wayy + cosf(a) * .95f, 3.4f); if (o) { o->turn = a; o->spin = (rnd() - .5f) * .12f; } if (rnd() < .3f + .4f * hard) { o = new_obj(NET, wayx + sinf(a) * .95f, wayy - cosf(a) * .95f, 3.4f); if (o) { o->turn = a; o->spin = 0; } } break; }
    default: next_thing = 1;
    }
}
static float off_line(const obj_t *o) { return fabsf(-(x - o->x) * sinf(o->turn) + (y - o->y) * cosf(o->turn)); } // from the beam of a net
static void meets_ship(obj_t *o)
{
    const float wide = .3f * SHIP[S.ship].girth / 100, d = hypotf((o->x - x) * .9f, o->y - y);
    switch (o->what) {
    case GATE:
        if (d < o->size && !F.dead) { chain++; F.found += (4 + trouble() / 5) * (chain < 5 ? chain : 5); F.heard.gate = true; rush = 1; burst(o->x, o->y, SHIP_Z, 7, 0x60c8ff, .5f); } else chain = 0;
        break;
    case RING: if (d < o->size) { F.heard.ring = true; burst(o->x, o->y, SHIP_Z, 5, 0x60ffa0, .4f); } else { F.missed++; F.heard.miss = true; } break;
    case NET: if (off_line(o) < .12f + wide * .8f) struck(15); break;
    case MINE: if (d < o->size + wide + .12f) { struck(20); burst(o->x, o->y, SHIP_Z, 8, 0xff5030, .8f); o->used = false; } break;
    default: if (d < o->size + wide + .7f) F.heard.pass = true;
        if (d < o->size * .8f + wide) struck(9 + (int)(clampf(o->size, 0, 1.2f) * 12));
    }
}
void flight_step(float dt, float tx, float ty)
{
    if (F.over) return;
    memset(&F.heard, 0, sizeof F.heard);
    F.t += dt;
    if (!rested) { restx = tx; resty = ty; rested = true; } // however the board is held at the start is straight ahead
    const float ease = clampf(F.t / 1.2f, 0, 1), left = F.last - F.t;
    rush -= dt * 1.5f;
    const float speed = (F.kind == CHASE ? 24 : F.kind == RACE ? 23 : 17) * (.35f + .65f * ease) * (1 + .25f * clampf(rush, 0, 1)) * (F.kind != FIGHT && left < 1.5f && !F.dead ? clampf(left / 1.5f, .25f, 1) : 1);
    boost = speed; F.wind = fabsf(windx) + fabsf(windy);
    // steering
    const float wx = clampf(px + (tx - restx) * 3.4f + windx * .7f, -WIDE, WIDE), wy = clampf(py + (ty - resty) * 3.4f + windy * .7f, -TALL, TALL), k = clampf(dt * 11 * SHIP[S.ship].agile / 100, 0, 1);
    const float ox = x, oy = y;
    if (!F.dead) { x += (wx - x) * k; y += (wy - y) * k; }
    if (dt > 0) { vx += ((x - ox) / dt - vx) * clampf(dt * 9, 0, 1); vy += ((y - oy) / dt - vy) * clampf(dt * 9, 0, 1); }
    camx += (x * .62f - camx) * clampf(dt * 5, 0, 1); camy += (y * .55f - camy) * clampf(dt * 5, 0, 1);
    safe -= dt; shake -= dt * 2.4f; flash -= dt * 3;
    for (int i = 0; i < LEN(star); i++) { star[i].z -= speed * 1.5f * dt; star[i].x += windx * dt * 9; star[i].y += windy * dt * 9; if (star[i].z < 1.2f) star[i] = (v3_t){ camx + (rnd() - .5f) * 26, camy + (rnd() - .5f) * 30, 38 + rnd() * 3 }; }
    if (F.kind != FIGHT) { if (left > 3) comes(dt, speed); }
    else { next_rock -= dt * .3f; if (next_rock < 0) { next_rock = .5f; wayx = x; wayy = y; new_obj(STONE, (rnd() - .5f) * 5.2f, (rnd() - .5f) * 5.6f, .42f + rnd() * .4f); } }
    for (int i = 0; i < LEN(obj); i++) {
        obj_t *r = &obj[i];
        if (!r->used) continue;
        const float oz = r->z;
        r->z -= speed * (r->what == COMET ? 1.25f : 1) * dt; r->turn += r->spin * dt * (r->what == NET ? 6.28f : 1);
        r->x += r->vx * dt; r->y += r->vy * dt;
        if (r->what == MINE && r->z < 16 && r->z > SHIP_Z) { const float d = hypotf(x - r->x, y - r->y); if (d > .1f && d < 1.5f) { r->x += (x - r->x) / d * dt * .28f; r->y += (y - r->y) / d * dt * .28f; } } // it creeps closer
        if (oz > SHIP_Z && r->z <= SHIP_Z + .01f) meets_ship(r);
        if (r->z < (r->what == GATE || r->what == RING || r->what == NET ? 1.2f : 2.1f)) r->used = false; // closer than this it would only be a blur
    }
    for (int i = 0; i < LEN(can); i++) {
        can_t *c = &can[i];
        if (!c->used) continue;
        const float oz = c->z;
        c->z -= speed * dt;
        if (oz > SHIP_Z && c->z <= SHIP_Z + .01f && hypotf(c->x - x, c->y - y) < .85f && !F.dead) { c->used = false; F.found += 5 + trouble() / 2 + pick(8); F.heard.catch_ = true; burst(c->x, c->y, SHIP_Z, 6, 0x50ffc0, .4f); }
        if (c->z < .5f) c->used = false;
    }
    // the other ship
    if (F.kind == FIGHT && !F.beaten && !F.dead) {
        foez += (15 - foez) * clampf(dt * 1.6f, 0, 1);
        const float T = F.t * P.pace, u = (P.look & 255) / 64.f, gx = (1.35f * sinf(T * (.7f + .1f * u)) + .45f * sinf(T * 1.9f + u)) * P.wild, gy = (1.15f * sinf(T * (.9f - .1f * u) + 2) + .4f * sinf(T * 1.6f)) * P.wild;
        foex += (clampf(gx, -1.7f, 1.7f) - foex) * clampf(dt * 3, 0, 1); foey += (clampf(gy, -1.7f, 1.7f) - foey) * clampf(dt * 3, 0, 1);
        next_shot -= dt; foe_shot -= dt;
        if (next_shot < 0 && foez < 18) { // the guns fire by themselves. They find the target if it is roughly ahead
            static int side;
            next_shot = .24f; side = !side;
            const bool on = hypotf(foex - x, foey - y) < .62f;
            shoot(true, x + (side ? .33f : -.33f), y, SHIP_Z + .5f, on ? foex : x, on ? foey : y, foez, 46);
            F.heard.shot = true;
        }
        if (foe_shot < 0 && foez < 18) {
            F.heard.theirs = true;
            const float slow = (1.15f - clampf(trouble(), 0, 70) * .008f) * (P.guns == 1 ? 1.25f : 1), ax = x + vx * .3f, ay = y + vy * .3f;
            if (P.guns == 2) { if (burst_left <= 0) burst_left = 3; foe_shot = --burst_left ? .17f : slow * 1.7f; } else foe_shot = slow;
            if (P.guns == 1) { shoot(false, foex, foey, foez - 1, ax - .55f, ay, SHIP_Z, 23); shoot(false, foex, foey, foez - 1, ax + .55f, ay, SHIP_Z, 23); } else shoot(false, foex, foey, foez - 1, ax, ay, SHIP_Z, 23);
        }
        if (left < .5f) { F.over = true; return; } // it gave up
    }
    for (int i = 0; i < LEN(bolt); i++) {
        bolt_t *b = &bolt[i];
        if (b->life <= 0) continue;
        const float oz = b->z;
        b->x += b->vx * dt; b->y += b->vy * dt; b->z += b->vz * dt; b->life -= dt;
        if (b->mine) {
            if (!F.beaten && oz < foez && b->z >= foez && hypotf(b->x - foex, b->y - foey) < .6f) {
                b->life = 0; F.foe_left -= guns() / P.tough; burst(b->x, b->y, foez - .4f, 2, 0xffd080, .5f);
                if (F.foe_left <= 0) { F.foe_left = 0; F.beaten = true; F.last = F.t + 1.6f; F.heard.boom = true; burst(foex, foey, foez, 18, 0xff8030, 2.2f); }
            }
        } else if (oz > SHIP_Z && b->z <= SHIP_Z && hypotf(b->x - x, b->y - y) < .46f) { b->life = 0; struck(11); }
    }
    if (F.kind == CHASE && !F.dead) { foe_shot -= dt; if (foe_shot < 0 && left > 1.5f) { foe_shot = .8f; F.heard.theirs = true; shoot(false, x + (rnd() - .5f) * 1.6f, y + .6f, .8f, x + (rnd() - .5f) * 2.4f, y + (rnd() - .5f) * 2, 20, 40); } } // it shoots past from behind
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
        art_line(ex, ey, sx, sy, s->z < 9 ? 2.2f : 1.4f, i & 3 ? 0xbcd0ff : F.tint[0], clampf(1.25f - s->z / 32, 0, .9f));
    }
    if (F.kind != FIGHT && sight.what) { // it slides by, first slowly
        const float q = clampf(F.t / F.last, 0, 1), X = CX + sight.side * (70 + 330 * q * q * q) - camx * 9, Y = sight.y - 30 * q - camy * 9, r = (16 + 60 * q * q) * sight.size;
        if (sight.what == 1) { art_glow(X, Y, r * 4, F.tint[1], .55f); art_glow(X, Y, r * 1.5f, 0xfff0d0, 1.2f); } // a sun
        else art_ball(sight.world, X, Y, r * (sight.what == 2 ? 1 : .5f), .3f + F.t * .01f, -.5f * sight.side, -.4f, true);
    }
    if (F.kind != FIGHT) { // the world ahead comes closer
        const float q = clampf(F.t / F.last, 0, 1), r = 5 + 22 * q * q + (left < 2 && !F.dead ? 60 * (1 - left / 2) * (1 - left / 2) : 0);
        if (is_base(F.to)) { const float s = 12 + 70 * q * q + (left < 3 && !F.dead ? 150 * (1 - left / 3) * (1 - left / 3) : 0); art_glow(CX - camx * 9, 150 - camy * 9, s * .8f, WORLD[F.to].tint, .35f); art_base(F.to, CX - camx * 9, 150 - camy * 9, s); }
        else art_ball(F.to, CX - camx * 9, 150 - camy * 9, r, F.t * .01f, -.6f, -.35f, true);
    }
    // from far to near
    bool drawn[LEN(obj)] = { 0 }, ship = F.dead;
    for (int n = 0; n <= LEN(obj); n++) {
        int b = -1;
        for (int i = 0; i < LEN(obj); i++) if (obj[i].used && !drawn[i] && (b < 0 || obj[i].z > obj[b].z)) b = i;
        if (!ship && (b < 0 || obj[b].z < SHIP_Z)) {
            ship = true;
            for (int i = 0; i < LEN(can); i++) if (can[i].used && at(can[i].x, can[i].y, can[i].z, &sx, &sy, &k)) { const float l = clampf(1.4f - can[i].z / 34, 0, 1), p = .85f + .15f * sinf(F.t * 9 + i); art_glow(sx, sy, k * .75f * p, 0x20c890, .8f * l); art_glow(sx, sy, k * .28f, 0xd8ffee, l); }
            if (F.kind == FIGHT && !F.beaten && at(foex, foey, foez, &sx, &sy, &k)) { // drawn in few pixels, so lights and lines do for it
                const float w = k * .95f, roll = cosf(F.t * .83f) * .5f, c = cosf(roll) * w, s = sinf(roll) * w; const uint32_t rgb = F.foe == PATROL_SHIP ? 0x5a9cff : 0xff4048;
                art_line(sx, sy, sx - c, sy - s, w * .16f, 0xcfc4d8, 1); art_line(sx, sy, sx + c, sy + s, w * .16f, 0xcfc4d8, 1);
                art_line(sx - c + s * .4f, sy - s - c * .4f, sx - c - s * .4f, sy - s + c * .4f, w * .13f, rgb, 1); art_line(sx + c + s * .4f, sy + s - c * .4f, sx + c - s * .4f, sy + s + c * .4f, w * .13f, rgb, 1);
                art_glow(sx, sy, w * .5f, 0xffffff, 1); art_glow(sx, sy, w * 1.1f, rgb, .8f);
            }
            for (int i = 0; i < LEN(bolt); i++) if (bolt[i].life > 0) { const bolt_t *p = &bolt[i]; if (at(p->x, p->y, p->z, &sx, &sy, &k) && at(p->x - p->vx * .03f, p->y - p->vy * .03f, p->z - p->vz * .03f, &ex, &ey, &e)) { const float w = clampf(k * .07f, 2, 9); art_line(ex, ey, sx, sy, w, p->mine ? 0x70e0ff : 0xff5038, 1); if (!p->mine) art_glow(sx, sy, w * 3, 0xff6040, .8f); } }
            if (at(x, y, SHIP_Z, &sx, &sy, &k) && !(safe > 0 && (int)(F.t * 16) & 1)) art_ship(S.ship, S.parts, sx, sy, 104 * (.6f + .4f * SHIP[S.ship].girth / 100), clampf(vx * .13f, -.7f, .7f), .2f + clampf(-vy * .07f, -.35f, .35f) + (y - camy) * .08f, clampf(vx * .05f, -.3f, .3f) + (x - camx) * -.1f, .75f + .2f * sinf(F.t * 43) + (F.kind == CHASE ? .25f : 0));
            if (F.kind == FIGHT && !F.beaten && at(x, y, 15, &sx, &sy, &k)) { const bool on = hypotf(foex - x, foey - y) < .62f; const uint32_t c = on ? 0x70ffb0 : 0x8090b0; for (int i = 0; i < 4; i++) { const float u = i & 1 ? 1 : -1, v = i & 2 ? 1 : -1; art_line(sx + u * 11, sy + v * 17, sx + u * 17, sy + v * 17, 1.5f, c, 1); art_line(sx + u * 17, sy + v * 11, sx + u * 17, sy + v * 17, 1.5f, c, 1); } }
        }
        if (b < 0) break;
        drawn[b] = true;
        const obj_t *r = &obj[b];
        if (!at(r->x, r->y, r->z, &sx, &sy, &k)) continue;
        const float near = clampf(1.25f - r->z / 42, .12f, 1);
        switch (r->what) {
        case GATE: for (int i = 0; i < 12; i++) { const float a = i * .5236f + r->turn, w = k * r->size * 1.1f; art_line(sx + w * cosf(a), sy + w * sinf(a), sx + w * cosf(a + .42f), sy + w * sinf(a + .42f), clampf(k * .07f, 1.5f, 9), i & 1 ? 0x50a8ff : 0xa0e8ff, near); } break;
        case RING: for (int i = 0; i < 8; i++) { const float a = i * .7854f + .39f, w = k * r->size * 1.15f; art_line(sx + w * cosf(a), sy + w * sinf(a), sx + w * cosf(a + .7854f), sy + w * sinf(a + .7854f), clampf(k * .05f, 1.5f, 7), i & 1 ? 0x30e080 : 0xa0ffc8, near); } break;
        case NET: {
            const float c = cosf(r->turn) * k * r->size, d = sinf(r->turn) * k * r->size, w = clampf(k * .09f, 1.5f, 12);
            art_line(sx - c, sy - d, sx, sy, w * 1.8f, 0xff2038, .8f * near); art_line(sx + c, sy + d, sx, sy, w * 1.8f, 0xff2038, .8f * near);
            art_line(sx - c, sy - d, sx, sy, w * .6f, 0xffc0b0, near); art_line(sx + c, sy + d, sx, sy, w * .6f, 0xffc0b0, near);
            break; }
        case MINE: { const float p = .6f + .4f * sinf(F.t * 11 + b); art_rock(1, r->turn, sx, sy, k * r->size * 1.2f, near * .8f, 0x8090a0); art_glow(sx, sy, k * .7f, 0xff2818, p * near); art_glow(sx, sy, k * .2f, 0xffd0c0, p * near); break; }
        case COMET: { float e; if (at(r->x - r->vx * .22f, r->y - r->vy * .22f, r->z + 4, &ex, &ey, &e)) art_line(ex, ey, sx, sy, clampf(k * r->size, 2, 40), F.tint[0], .8f * near); art_rock(r->kind, r->turn, sx, sy, k * r->size, near, 0xffe8d8); art_glow(sx, sy, k * r->size * 1.9f, 0xfff0d8, .7f * near); break; }
        default: art_rock(r->kind, r->turn, sx, sy, k * r->size * 1.15f, near, stone);
        }
    }
    for (int i = 0; i < LEN(spark); i++) if (spark[i].life > 0 && at(spark[i].x, spark[i].y, spark[i].z, &sx, &sy, &k)) { const float l = spark[i].life / spark[i].all; art_glow(sx, sy, k * spark[i].r * (1.3f - l * .6f), spark[i].rgb, l * 1.2f); }
}
float flight_power(void) { return boost / 17; }
