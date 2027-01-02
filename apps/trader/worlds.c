// Makes the pictures of worlds that nobody drew: from a number, a kind and a hue. A little in every frame, because one takes a while.
#include <math.h>
#include <string.h>
#include "art.h"
#define MINI_W 160
#define MINI_H 80
#define CLAMP(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))
typedef struct { uint8_t pal[2048], tex[MINI_W * MINI_H]; } mini_t;
static mini_t *mini;                          // one for each world here, half as wide as the ones in trader.bin
static struct { uint8_t *tex; int world, rows; uint32_t used; } full[2]; // and two as wide: where the ship is, and where it goes
static int rows[WORLDS], across;              // and how far the row that is being made has come
static bool making_small;
static uint32_t turn;
static APP_SLOW uint8_t P[512];
typedef struct { float x, y, z, r; } hole_t;
static struct { int world; v3_t off; float f, sea, cloud, cap, warp, bands, spot, spoty; hole_t hole[18]; int holes; } W = { -1 };
static uint32_t dice;
static float rnd(void) { dice = dice * 1664525 + 1013904223; return (dice >> 8) / 16777216.f; }

static inline float fade(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
static const float SLOPE[16][3] = { { 1, 1, 0 }, { -1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 }, { 1, 0, 1 }, { -1, 0, 1 }, { 1, 0, -1 }, { -1, 0, -1 }, { 0, 1, 1 }, { 0, -1, 1 }, { 0, 1, -1 }, { 0, -1, -1 }, { 1, 1, 0 }, { 0, -1, 1 }, { -1, 1, 0 }, { 0, -1, -1 } };
static inline float slope(int h, float x, float y, float z) { const float *s = SLOPE[h & 15]; return s[0] * x + s[1] * y + s[2] * z; }
static APP_HOT float noise(float x, float y, float z)
{
    int X = (int)x, Y = (int)y, Z = (int)z; // floorf() is a call, and this runs a dozen times for every dot
    X -= x < X; Y -= y < Y; Z -= z < Z;
    x -= X; y -= Y; z -= Z;
    X &= 255; Y &= 255; Z &= 255;
    const float a = fade(x), b = fade(y), c = fade(z);
    const int A = P[X] + Y, B = P[X + 1] + Y, AA = P[A & 255] + Z, AB = P[(A + 1) & 255] + Z, BA = P[B & 255] + Z, BB = P[(B + 1) & 255] + Z;
#define MIX(p, q, t) ((p) + ((q) - (p)) * (t))
    const float p0 = slope(P[AA], x, y, z), p1 = slope(P[BA], x - 1, y, z), p2 = slope(P[AB], x, y - 1, z), p3 = slope(P[BB], x - 1, y - 1, z);
    const float q0 = slope(P[AA + 1], x, y, z - 1), q1 = slope(P[BA + 1], x - 1, y, z - 1), q2 = slope(P[AB + 1], x, y - 1, z - 1), q3 = slope(P[BB + 1], x - 1, y - 1, z - 1);
    const float u0 = MIX(p0, p1, a), u1 = MIX(p2, p3, a), v0 = MIX(q0, q1, a), v1 = MIX(q2, q3, a), u = MIX(u0, u1, b), v = MIX(v0, v1, b);
    return MIX(u, v, c);
}
static APP_HOT float fbm(float x, float y, float z, int o) { float s = 0, a = .5f; while (o--) { s += a * noise(x, y, z); x = x * 2.03f + 11; y = y * 2.03f + 5; z = z * 2.03f + 3; a *= .5f; } return s; }
static APP_HOT float ridge(float x, float y, float z, int o) { float s = 0, a = .5f; while (o--) { s += a * (1 - fabsf(noise(x, y, z)) * 2); x = x * 2.1f + 7; y *= 2.1f; z = z * 2.1f + 9; a *= .5f; } return s; }
static float smooth(float a, float b, float x) { x = CLAMP((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }

/* ---------- colours: 128 for the ground, 64 for what lies over it and 64 that shine ---------- */
typedef struct { float h, s, v; } hsv_t; // h: added to the hue of the world
static void colours(uint8_t *pal, const world_t *w)
{
    dice = w->seed * 31 + 7; rnd();
    const float h = w->hue / 256.f, h2 = w->seed & 3 ? .5f + .14f * rnd() : rnd(); // h2: of the sea
    static const hsv_t G[KINDS][5] = { // from low to high
        [GARDEN] = { { 0, .5f, .8f }, { 0, .6f, .58f }, { .03f, .7f, .36f }, { -.1f, .42f, .46f }, { -.14f, .3f, .7f } },
        [LAVA] = { { 0, .5f, .1f }, { 0, .48f, .22f }, { .01f, .45f, .38f }, { .02f, .4f, .5f }, { .03f, .35f, .62f } },
        [ICE] = { { .02f, .75f, .42f }, { 0, .5f, .7f }, { 0, .25f, .9f }, { -.02f, .1f, .97f }, { 0, 0, 1 } },
        [CITY] = { { 0, .55f, .22f }, { 0, .42f, .34f }, { .02f, .36f, .48f }, { .03f, .3f, .62f }, { .04f, .2f, .76f } },
        [DESERT] = { { -.03f, .8f, .34f }, { -.01f, .78f, .58f }, { 0, .7f, .76f }, { .02f, .58f, .9f }, { .04f, .38f, .97f } },
        [JUNGLE] = { { -.04f, .8f, .24f }, { -.02f, .76f, .42f }, { 0, .68f, .64f }, { .03f, .56f, .85f }, { .05f, .35f, .97f } },
        [GAS] = { { -.04f, .62f, .46f }, { -.02f, .58f, .7f }, { .02f, .44f, .9f }, { .04f, .22f, .98f }, { -.05f, .5f, .84f } },
        [MOON] = { { 0, .34f, .1f }, { 0, .3f, .26f }, { .02f, .25f, .46f }, { .03f, .2f, .68f }, { .03f, .1f, .9f } },
        [OCEAN] = { { .1f, .4f, .8f }, { .0f, .5f, .5f }, { .02f, .6f, .36f }, { 0, .4f, .44f }, { 0, .2f, .8f } },
        [TEMPEST] = { { -.06f, .8f, .2f }, { -.03f, .74f, .42f }, { 0, .66f, .68f }, { .04f, .5f, .9f }, { .07f, .26f, .98f } },
    };
    const bool sea = w->kind == GARDEN || w->kind == OCEAN || w->kind == CITY || w->kind == JUNGLE;
    for (int i = 0; i < 256; i++) {
        float g = i < 128 ? i / 127.f : i < 192 ? (i & 15) / 15.f : (i & 7) / 7.f;
        uint32_t c;
        if (sea && g < .42f) { const float q = g / .42f; c = hsv(h2 - .04f * q, .92f - .22f * q, .26f + .5f * q * q); if (w->kind == CITY) c = hsv(h2, .7f, .18f + .18f * q); }
        else {
            const float q = CLAMP(sea ? (g - .42f) / .58f : g, 0, .999f) * 4; const int k = (int)q; const hsv_t a = G[w->kind][k], b = G[w->kind][k + 1];
            c = hsv(h + MIX(a.h, b.h, q - k), MIX(a.s, b.s, q - k), MIX(a.v, b.v, q - k));
        }
        int r = c >> 16, gr = c >> 8 & 255, b = c & 255; uint32_t l = 0;
        if (i >= 128 && i < 192) { const int k = (i >> 4) - 7; const uint32_t o = w->kind == GAS ? hsv(h + .5f + .1f * (w->seed >> 5 & 3), .7f, .8f) : w->kind == DESERT ? hsv(h - .04f, .75f, .3f) : 0xf8fbff; r += ((int)(o >> 16) - r) * k >> 2; gr += ((int)(o >> 8 & 255) - gr) * k >> 2; b += ((int)(o & 255) - b) * k >> 2; }
        if (i >= 192) {
            const float q = ((i >> 3) - 23) / 8.f; // how bright
            const float lh = w->kind == LAVA ? (w->seed & 12 ? .02f + .1f * q : h + .5f + .1f * q) : w->kind == JUNGLE ? h + .45f : w->kind == CITY ? .1f : h + .35f;
            l = hsv(lh, .95f - .75f * q * q, fminf(1, q * 1.3f));
            if (w->kind == LAVA) { r += ((int)(l >> 16) - r) * q; gr += ((int)(l >> 8 & 255) - gr) * q; b += ((int)(l & 255) - b) * q; }
        }
        uint8_t *p = pal + i * 8;
        p[0] = r; p[1] = gr; p[2] = b; p[3] = 0; p[4] = l >> 16; p[5] = l >> 8; p[6] = l; p[7] = 0;
    }
}
/* ---------- the ground ---------- */
static void plan(int world)
{
    const world_t *w = &WORLD[world];
    W.world = world; dice = w->seed; rnd();
    W.off = (v3_t){ rnd() * 200, rnd() * 200, rnd() * 200 };
    W.f = 1.3f + rnd() * 1.3f; W.sea = w->kind == OCEAN ? .1f + rnd() * .1f : w->kind == JUNGLE ? -.12f + rnd() * .1f : -.1f + rnd() * .16f;
    W.cloud = rnd(); W.cap = .7f + rnd() * .35f; W.warp = rnd(); W.bands = 4 + rnd() * 8; W.spot = rnd() * 6.28f; W.spoty = (rnd() - .5f) * .9f;
    W.holes = w->kind == MOON ? 18 : w->kind == DESERT ? 5 : w->kind == ICE ? 4 : 0;
    for (int i = 0; i < W.holes; i++) { const float z = rnd() * 2 - 1, a = rnd() * 6.28f, q = sqrtf(1 - z * z), k = rnd(); W.hole[i] = (hole_t){ q * cosf(a), z, q * sinf(a), .07f + .36f * k * k * k }; }
}
static APP_HOT void row(uint8_t *tex, int w, int h, int j, int from, int to)
{
    static const uint8_t BAY[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    const int kind = WORLD[W.world].kind;
    const float la = ((j + .5f) / h - .5f) * 3.14159265f, y = sinf(la), cl = cosf(la);
    const int fine = w > MINI_W;
    for (int i = from; i < to; i++) {
        const float lo = (i + .5f) / w * 6.2831853f, x = cl * cosf(lo), z = cl * sinf(lo), d = (BAY[(j & 3) << 2 | (i & 3)] + .5f) / 16;
        const float X = x * W.f + W.off.x, Y = y * W.f + W.off.y, Z = z * W.f + W.off.z;
        float g = .5f, over = 0, lit = 0, dent = 0;
        for (int k = 0; k < W.holes; k++) { const hole_t *o = &W.hole[k]; const float e = 2 * (1 - (x * o->x + y * o->y + z * o->z)), q = o->r * o->r; if (e < q * 2.25f) { const float r = sqrtf(e / q); if (r < 1) dent += -.5f + .9f * r * r * r * r; else { const float s = 1 - (r - 1) * 2; dent += .4f * s * s; } } }
        switch (kind) {
        case GARDEN: case OCEAN: {
            const float n = fbm(X, Y, Z, 4 + fine), a = n - W.sea;
            g = a < 0 ? .42f * CLAMP(1 + a * 4.5f, 0, .99f) : .43f + a * 1.7f;
            const float t = W.warp * 2 * noise(X * 2, Y * 2, Z * 2), c = fbm(x * 2.4f + W.off.y, y * 4.4f + t + W.off.z, z * 2.4f + W.off.x, 3 + fine);
            over = fmaxf(smooth(.22f - .2f * W.cloud, .46f - .2f * W.cloud, c) * .95f, smooth(W.cap, W.cap + .06f, fabsf(y) + n * .25f));
            break; }
        case LAVA: { const float n = fbm(X * 2.4f, Y * 2.4f, Z * 2.4f, 3 + fine), c = ridge(X * 1.3f, Y * 1.3f, Z * 1.3f, 4); g = .5f + n * 1.2f; lit = smooth(.66f + .06f * W.cloud, .84f, c + n * .14f); break; }
        case ICE: { const float n = fbm(X * 1.3f, Y * 1.3f, Z * 1.3f, 4), c = ridge(X + 5, Y, Z, 4 + fine); g = .62f + n * 1.1f + dent * .25f - smooth(.7f, .86f, c) * .55f; break; }
        case CITY: {
            const float n = fbm(X, Y, Z, 4), a = n - W.sea;
            g = a < 0 ? .42f * CLAMP(1 + a * 4, 0, .99f) : .46f + a * 1.4f;
            if (a > 0) { const float s = fmaxf(smooth(.74f, .92f, ridge(X * 2.2f, Y * 2.2f, Z * 2.2f, 3)), smooth(.1f, .36f, noise(x * 24, y * 24, z * 24)) * .9f); lit = s * smooth(-.12f, .16f, fbm(X * 1.4f + 4, Y * 1.4f, Z * 1.4f, 2) + .06f); }
            break; }
        case DESERT: { const float t = fbm(X, Y, Z, 3), n = fbm(x * 1.5f + t + W.off.x, y * W.bands + t * 2 + W.off.y, z * 1.5f + W.off.z, 3 + fine); g = .5f + n * 1.35f + sinf(y * (20 + W.bands * 3) + t * 24) * .05f + dent * .2f; over = smooth(.1f, .35f, -dent) * .5f; break; }
        case JUNGLE: {
            const float n = fbm(X, Y, Z, 4), a = n - W.sea;
            g = a < 0 ? .42f * CLAMP(1 + a * 4, 0, .99f) : .46f + a * 1.5f;
            if (a > -.03f) lit = fmaxf(smooth(.74f, .9f, ridge(X * 1.6f, Y * 1.6f, Z * 1.6f, 4)), smooth(.3f, .52f, noise(x * 18, y * 18, z * 18))) * .9f;
            break; }
        case GAS: {
            const float t = fbm(x * 2.2f + W.off.x, y * 5 + W.off.y, z * 2.2f + W.off.z, 3 + fine), b = noise(W.off.x, y * W.bands + t * (.6f + W.warp), 1) + .5f * noise(9, y * W.bands * 2.4f + t * 1.7f, 4);
            float a = atan2f(z, x) - W.spot + 3.14159265f; if (a < 0) a += 6.2831853f; if (a > 6.2831853f) a -= 6.2831853f; a -= 3.14159265f;
            g = .5f + b * .85f; over = W.cloud > .35f ? smooth(.5f, .24f, hypotf(a * 1.1f * cl, (y - W.spoty) * 3.2f) + t * .3f) * .9f : 0;
            break; }
        case MOON: { const float n = fbm(X * 1.7f, Y * 1.7f, Z * 1.7f, 4 + fine); g = .46f + n * .75f + dent * .6f; lit = smooth(.44f, .54f, noise(x * 26, y * 26, z * 26)) * smooth(0, .15f, fbm(X, Y + 7, Z, 2)) * W.cloud; break; }
        default: { const float q = fbm(X * .8f, Y * 1.3f, Z * .8f, 3), r = fbm(X * .8f + q * 2.6f, Y * 1.6f + q * 1.5f, Z * .8f + 3, 3 + fine); g = .5f + r * 1.7f; over = smooth(.2f, .5f, q + r * .4f) * .4f; } // a storm all over
        }
        g = CLAMP(g, 0, 1);
        const int l = (int)(lit * 8 + d * .99f), o = (int)(over * 4 + d * .99f);
        tex[j * w + i] = l > 0 ? 192 + ((l > 8 ? 8 : l) - 1) * 8 + (int)(g * 7 + d * .99f) : o > 0 ? 128 + ((o > 4 ? 4 : o) - 1) * 16 + (int)(g * 15 + d * .99f) : (int)(g * 126 + d);
    }
}

/* ---------- which one is next ---------- */
size_t worlds_need(void) { return sizeof(mini_t) * WORLDS + 2 * TEX_W * TEX_H; }
void worlds_memory(uint8_t *p)
{
    mini = (mini_t *)p;
    if (!p) return;
    p += sizeof(mini_t) * WORLDS;
    full[0].tex = p; full[1].tex = p + TEX_W * TEX_H;
    if (!P[0] && !P[1]) { dice = 7; for (int i = 0; i < 256; i++) P[i] = i; for (int i = 255; i > 0; i--) { const int j = (int)(rnd() * (i + 1)); const uint8_t t = P[i]; P[i] = P[j]; P[j] = t; } memcpy(P + 256, P, 256); }
    worlds_new();
}
void worlds_new(void)
{
    W.world = full[0].world = full[1].world = -1;
    memset(rows, 0, sizeof rows);
    if (!mini || WORLD[0].kind == DRAWN) return;
    memset(mini, 0, sizeof(mini_t) * WORLDS);
    for (int i = 0; i < worlds; i++) colours(mini[i].pal, &WORLD[i]);
}
bool worlds_grow(int n, int want) // n: quarter rows of a small one, 40 dots each. want: the world that is seen large. True: something changed
{
    if (!mini || WORLD[0].kind == DRAWN) return false;
    if (want >= worlds) want = 0;
    int f = full[0].world == want ? 0 : full[1].world == want ? 1 : -1;
    if (f < 0) { f = full[0].used > full[1].used; full[f].world = want; full[f].rows = 0; }
    full[f].used = ++turn;
    bool any = false;
    while (n > 0) {
        int w = want;
        if (rows[w] == MINI_H && full[f].rows == TEX_H) for (w = 0; w < worlds && rows[w] == MINI_H; w++) { }
        if (w == worlds) break;
        if (W.world != w) { plan(w); across = 0; }
        const bool small = rows[w] < MINI_H;
        if (small != making_small) { making_small = small; across = 0; }
        const int wide = small ? MINI_W : TEX_W, to = across + n * 40 > wide ? wide : across + n * 40;
        row(small ? mini[w].tex : full[f].tex, wide, small ? MINI_H : TEX_H, small ? rows[w] : full[f].rows, across, to);
        n -= (to - across) / 40;
        across = to;
        if (across == wide) { across = 0; if (small) rows[w]++; else full[f].rows++; }
        any = true;
    }
    return any;
}
void worlds_look(int w, look_t *l)
{
    if (WORLD[w].kind == DRAWN || !mini) { const uint8_t *p = art + AT_WORLDS + w * (2048 + TEX_W * TEX_H); *l = (look_t){ p, p + 2048, TEX_W, TEX_H }; return; }
    *l = (look_t){ mini[w].pal, mini[w].tex, MINI_W, MINI_H };
    for (int i = 0; i < 2; i++) if (full[i].world == w && full[i].rows == TEX_H) l->tex = full[i].tex, l->w = TEX_W, l->h = TEX_H;
}
