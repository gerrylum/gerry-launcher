#include <math.h>
#include <string.h>
#include "art.h"
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CLAMP(v, a, b) MIN(MAX(v, a), b)
#ifdef __wasm__
static const uint8_t trader_bin[] __attribute__((aligned(16))) = {
#embed "trader.bin"
};
#else
APP_FILE(trader_bin, "trader.bin");
#endif
const uint8_t *art = trader_bin;

enum { BALL, ROCK, GLOW, LINE, SHIP };
typedef struct { uint8_t what, a, moves; rect_t b; uint32_t rgb; float x, y, r, s, t, u; } thing_t;
#define THINGS 200
static APP_SLOW thing_t list[THINGS];
static int count;
static rect_t was[THINGS]; static int nwas; // where moving things were in the picture before
static bool all = true;
static uint16_t *sky;                      // the whole background
static uint32_t sky_key = 1;
#define SHIP_W 224                         // the largest ship, in pixels
#define SHIP_H 168
static uint16_t *paint_; static uint16_t *depth;  // the ship at twice the size
static uint8_t *done;                      // and at its own: two bytes of colour, one of cover
static struct { int w, h, x, y; } ship;
static uint8_t ASIN[1025];                 // -1 to 1 -> -90 to 90 degrees, 0 to 255
static uint8_t ROOT[513];                  // square root, 0 to 255
static APP_FAST const uint8_t BAY[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

bool art_memory(void *mem, size_t n)
{
    sky = 0;
    sky_key = 1;
    if (!mem) return false;
    if (!ROOT[512]) {
        for (int i = 0; i <= 1024; i++) ASIN[i] = (uint8_t)(asinf(i / 512.f - 1) / 3.14159265f * 255 + 127.5f);
        for (int i = 0; i <= 512; i++) ROOT[i] = (uint8_t)(sqrtf(i / 512.f) * 255 + .5f);
    }
    uint8_t *p = mem;
    sky = (uint16_t *)p; p += SCR_W * SCR_H * 2;
    paint_ = (uint16_t *)p; p += SHIP_W * SHIP_H * 8;
    depth = (uint16_t *)p; p += SHIP_W * SHIP_H * 8;
    done = p; p += SHIP_W * SHIP_H * 3;
    all = true;
    return (size_t)(p - (uint8_t *)mem) <= n;
}
static inline uint16_t pack(int r, int g, int b, int q) // q 0 to 15 spreads what 16 bits cannot show
{
    r += q >> 1; g += q >> 2; b += q >> 1;
    return (r > 255 ? 255 : r) >> 3 << 11 | (g > 255 ? 255 : g) >> 2 << 5 | (b > 255 ? 255 : b) >> 3;
}
static inline uint16_t add(uint16_t p, int r, int g, int b, int q)
{
    return pack((p >> 11 << 3) + r, (p >> 5 & 63) * 4 + g, (p & 31) * 8 + b, q);
}
#define R_(c) ((c) >> 16 & 255)
#define G_(c) ((c) >> 8 & 255)
#define B_(c) ((c) & 255)

void art_sky(uint32_t tint, int seed)
{
    if (!sky || sky_key == (tint ^ (uint32_t)seed << 24)) return;
    sky_key = tint ^ (uint32_t)seed << 24;
    const uint8_t *d = art + AT_DUST;
    const bool fx = seed & 1, fy = seed & 2;
    const int r = R_(tint), g = G_(tint), b = B_(tint);
    for (int y = 0; y < SCR_H; y++) {
        const int Y = fy ? SCR_H - 1 - y : y, j = Y >> 3, v = Y & 7;
        const uint8_t *p = d + j * DUST_W, *q = p + DUST_W;
        for (int x = 0; x < SCR_W; x++) {
            const int X = fx ? SCR_W - 1 - x : x, i = X >> 3, u = X & 7;
            const int k = ((p[i] * (8 - u) + p[i + 1] * u) * (8 - v) + (q[i] * (8 - u) + q[i + 1] * u) * v) >> 6, l = k * k >> 8;
            const int z = BAY[(y & 3) << 2 | (x & 3)];
            sky[y * SCR_W + x] = k < 6 ? 0 : pack((r * (k + l)) >> 11, (g * (k + l)) >> 11, (b * (k + l) + 40 * l) >> 11, z);
        }
    }
    uint32_t h = seed * 7919 + 77;
    for (int i = 0; i < 150; i++) {
        h = h * 1664525 + 1013904223; const int x = 2 + (h >> 8) % (SCR_W - 4);
        h = h * 1664525 + 1013904223; const int y = 2 + (h >> 8) % (SCR_H - 4);
        h = h * 1664525 + 1013904223; const int l = 50 + (h >> 24), c = h >> 9 & 3;
        uint16_t *p = sky + y * SCR_W + x;
        const int R = c == 1 ? l * 3 / 4 : l, B = c == 2 ? l * 3 / 4 : l;
        *p = add(*p, R, l * 7 / 8, B, 4);
        if (l > 190) { const int m = (l - 150) / 2; p[1] = add(p[1], m, m, m, 4); p[-1] = add(p[-1], m, m, m, 4); p[SCR_W] = add(p[SCR_W], m, m, m, 4); p[-SCR_W] = add(p[-SCR_W], m, m, m, 4); }
    }
    all = true;
}

/* ---------- the list ---------- */
void art_clear(void) { count = 0; ship.w = 0; }
void art_all(void) { all = true; }
static thing_t *put(int what, float x0, float y0, float x1, float y1)
{
    const rect_t b = { MAX(0, (int)floorf(MAX(x0, -999))), MAX(0, (int)floorf(MAX(y0, -999))), MIN(SCR_W, (int)ceilf(MIN(x1, 2999))), MIN(SCR_H, (int)ceilf(MIN(y1, 2999))) };
    if (b.x0 >= b.x1 || b.y0 >= b.y1 || count == THINGS) return 0;
    thing_t *t = &list[count++];
    t->what = what; t->b = b; t->moves = 1;
    return t;
}
#define RINGS 2.2f
#define HALO 1.16f
void art_ball(int world, float x, float y, float r, float turn, float lx, float ly, bool moves)
{
    const float w = world == GOLIATH ? r * RINGS : r * HALO, h = r * HALO;
    thing_t *t = put(BALL, x - w - 1, y - h - 1, x + w + 1, y + h + 1);
    if (!t) return;
    t->a = world; t->x = x; t->y = y; t->r = r; t->s = lx; t->t = ly; t->u = turn - floorf(turn); t->moves = moves;
}
void art_rock(int kind, float turn, float x, float y, float size, float light)
{
    thing_t *t = put(ROCK, x - size, y - size, x + size, y + size);
    if (!t) return;
    t->a = kind * ROCK_TURNS + (int)((turn - floorf(turn)) * ROCK_TURNS) % ROCK_TURNS; t->x = x; t->y = y; t->r = size; t->s = light;
}
void art_glow(float x, float y, float r, uint32_t rgb, float s)
{
    thing_t *t = put(GLOW, x - r, y - r, x + r, y + r);
    if (!t) return;
    t->x = x; t->y = y; t->r = r; t->rgb = rgb; t->s = s;
}
void art_line(float x0, float y0, float x1, float y1, float w, uint32_t rgb, float s)
{
    thing_t *t = put(LINE, MIN(x0, x1) - w, MIN(y0, y1) - w, MAX(x0, x1) + w, MAX(y0, y1) + w);
    if (!t) return;
    t->x = x0; t->y = y0; t->t = x1; t->u = y1; t->r = w; t->rgb = rgb; t->s = s;
}

/* ---------- ships: made of tubes with a changing cross section, and flat plates ---------- */
typedef struct { float z, w, h, y; uint32_t rgb; } ring_t; // the colour of the piece up to the next one
static float m[9], scale, midx, midy;
static v3_t rot(v3_t p) { return (v3_t){ m[0] * p.x + m[1] * p.y + m[2] * p.z, m[3] * p.x + m[4] * p.y + m[5] * p.z, m[6] * p.x + m[7] * p.y + m[8] * p.z }; }
static v3_t flat(v3_t p) { const v3_t q = rot(p); const float k = scale * 9 / (9 + q.z); return (v3_t){ midx + q.x * k, midy + q.y * k, q.z }; }
static void tri(v3_t a, v3_t b, v3_t c, uint32_t rgb, bool bright)
{
    const v3_t u = { b.x - a.x, b.y - a.y, b.z - a.z }, v = { c.x - a.x, c.y - a.y, c.z - a.z };
    v3_t n = rot((v3_t){ u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x });
    float l = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
    if (l < 1e-6f) return;
    l = (n.z > 0 ? -1 : 1) / l; // towards the eye, whichever way it was wound
    n.x *= l; n.y *= l; n.z *= l;
    const float d = MAX(0, n.x * -.45f + n.y * -.75f + n.z * -.48f), e = MAX(0, d * 1.9f - 1.25f);
    const float s = bright ? 1 : .3f + .78f * d, w = bright ? 0 : e * 150;
    const uint16_t col = pack((int)(R_(rgb) * s + w), (int)(G_(rgb) * s + w), (int)(B_(rgb) * s + w + (bright ? 0 : 10)), 7);
    v3_t p[3] = { flat(a), flat(b), flat(c) };
    const int W = ship.w * 2, H = ship.h * 2;
    const float area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[1].y - p[0].y) * (p[2].x - p[0].x);
    if (fabsf(area) < .05f) return;
    const float dzx = ((p[1].z - p[0].z) * (p[2].y - p[0].y) - (p[2].z - p[0].z) * (p[1].y - p[0].y)) / area, dzy = ((p[2].z - p[0].z) * (p[1].x - p[0].x) - (p[1].z - p[0].z) * (p[2].x - p[0].x)) / area;
    const int y0 = MAX(0, (int)ceilf(MIN(p[0].y, MIN(p[1].y, p[2].y)) - .5f)), y1 = MIN(H, (int)ceilf(MAX(p[0].y, MAX(p[1].y, p[2].y)) - .5f));
    for (int y = y0; y < y1; y++) {
        const float Y = y + .5f; float lo = 1e9f, hi = -1e9f;
        for (int i = 0; i < 3; i++) {
            const v3_t *q = &p[i], *r = &p[(i + 1) % 3];
            if ((q->y <= Y) == (r->y <= Y)) continue;
            const float x = q->x + (r->x - q->x) * (Y - q->y) / (r->y - q->y);
            lo = MIN(lo, x); hi = MAX(hi, x);
        }
        const int x0 = MAX(0, (int)ceilf(lo - .5f)), x1 = MIN(W, (int)ceilf(hi - .5f));
        float z = (p[0].z + 8 + (x0 + .5f - p[0].x) * dzx + (Y - p[0].y) * dzy) * 4000;
        uint16_t *o = paint_ + y * W, *dp = depth + y * W;
        for (int x = x0; x < x1; x++, z += dzx * 4000) { const uint16_t k = (uint16_t)CLAMP(z, 0, 65000); if (k < dp[x]) { dp[x] = k; o[x] = col; } }
    }
}
static void quad(v3_t a, v3_t b, v3_t c, v3_t d, uint32_t rgb, bool bright) { tri(a, b, c, rgb, bright); tri(a, c, d, rgb, bright); }
static void tube(const ring_t *r, int n, float x, int sides, uint32_t end)
{
    v3_t p[2][12];
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < sides; k++) { const float a = (k + .5f) * 6.2831853f / sides; p[i & 1][k] = (v3_t){ x + r[i].w * cosf(a), r[i].y + r[i].h * sinf(a), r[i].z }; }
        if (i) for (int k = 0; k < sides; k++) { const int l = (k + 1) % sides; quad(p[~i & 1][k], p[~i & 1][l], p[i & 1][l], p[i & 1][k], r[i - 1].rgb, false); }
        else for (int k = 1; k + 1 < sides; k++) tri(p[0][0], p[0][k], p[0][k + 1], end, end & 1 << 24);
    }
}
static void plate(v3_t a, v3_t b, v3_t c, v3_t d, float h, uint32_t rgb) // a wing, h thick
{
    const v3_t A = { a.x, a.y + h, a.z }, B = { b.x, b.y + h * .3f, b.z }, C = { c.x, c.y + h * .3f, c.z }, D = { d.x, d.y + h, d.z };
    quad(a, b, c, d, rgb, false); quad(A, B, C, D, rgb, false); quad(a, b, B, A, rgb, false); quad(b, c, C, B, rgb, false); quad(d, c, C, D, rgb, false);
}
#define LIT (1u << 24)
void art_ship(int kind, float x, float y, float size, float roll, float pitch, float yaw, float flame)
{
    if (!sky || ship.w) return;
    const float k = size / 2.9f;
    int w = ((int)(size * 1.24f) + 8) & ~1, h = ((int)(size * .9f) + 8) & ~1;
    w = MIN(w, SHIP_W); h = MIN(h, SHIP_H);
    const float cr = cosf(roll), sr = sinf(roll), cp = cosf(pitch), sp = sinf(pitch), cy = cosf(yaw), sy = sinf(yaw);
    // first yaw, then pitch, then roll
    const float a[9] = { cy, 0, sy, sp * sy, cp, -sp * cy, -cp * sy, sp, cp * cy };
    for (int i = 0; i < 3; i++) { m[i] = cr * a[i] - sr * a[3 + i]; m[3 + i] = sr * a[i] + cr * a[3 + i]; m[6 + i] = a[6 + i]; }
    ship.w = w; ship.h = h; ship.x = (int)floorf(x - w / 2.f); ship.y = (int)floorf(y - h / 2.f);
    scale = k * 2; midx = (x - ship.x) * 2; midy = (y - ship.y) * 2;
    memset(depth, 0xFF, w * h * 8);
    v3_t jet[3]; int jets = 0; uint32_t fire = 0xff9a50;
    if (kind == TRADER) {
        static const ring_t BODY[] = { { -1.35f, .3f, .24f, 0, 0x8d98a8 }, { -1.15f, .46f, .36f, 0, 0xe9edf2 }, { -.1f, .46f, .38f, 0, 0xff6a3c }, { .12f, .45f, .37f, 0, 0xe9edf2 }, { .75f, .36f, .28f, .02f, 0xe9edf2 }, { 1.4f, .16f, .12f, .08f, 0xff6a3c }, { 1.6f, .02f, .02f, .1f, 0 } };
        static const ring_t CAB[] = { { .05f, .02f, .02f, -.34f, 0x2d6f8c }, { .3f, .2f, .17f, -.27f, 0x59c4e6 }, { .7f, .16f, .13f, -.2f, 0x2d6f8c }, { 1.05f, .02f, .02f, -.1f, 0 } };
        static const ring_t POD[] = { { -1.5f, .15f, .15f, .06f, 0x5b6472 }, { -1.3f, .22f, .22f, .06f, 0xc9d0da }, { -.5f, .24f, .24f, .06f, 0xff6a3c }, { -.36f, .22f, .22f, .06f, 0xc9d0da }, { .1f, .1f, .1f, .06f, 0 } };
        tube(BODY, 7, 0, 8, 0x59616e); tube(CAB, 4, 0, 6, 0x2d6f8c);
        for (int s = -1; s < 2; s += 2) {
            tube(POD, 5, s * 1.02f, 8, 0xffc890 | LIT);
            plate((v3_t){ s * .36f, 0, .35f }, (v3_t){ s * 1.02f, .04f, -.15f }, (v3_t){ s * 1.02f, .04f, -.95f }, (v3_t){ s * .36f, 0, -1 }, .1f, 0xb4bdca);
            plate((v3_t){ s * 1.18f, .06f, -.55f }, (v3_t){ s * 1.45f, -.02f, -.95f }, (v3_t){ s * 1.45f, -.02f, -1.3f }, (v3_t){ s * 1.18f, .06f, -1.2f }, .06f, 0xff6a3c);
            jet[jets++] = (v3_t){ s * 1.02f, .06f, -1.5f };
            const float c = .5f; // crates under the wings, as many as the hold takes
            for (int i = 0; i <= part(HOLD); i++) { const float z = -.85f + i * .33f, X = s * .68f, e = .14f, t = .1f, b = .36f; const uint32_t q = i & 1 ? 0x3fb6a0 : 0xf2b53c; const v3_t A = { X - e, t, z }, B = { X + e, t, z }, C = { X + e, b, z }, D = { X - e, b, z }; const v3_t A2 = { X - e, t, z + c * .56f }, B2 = { X + e, t, z + c * .56f }, C2 = { X + e, b, z + c * .56f }, D2 = { X - e, b, z + c * .56f }; quad(A, B, C, D, q, false); quad(B, B2, C2, C, q, false); quad(A, A2, D2, D, q, false); quad(D, C, C2, D2, q, false); quad(A2, B2, C2, D2, q, false); }
        }
        plate((v3_t){ -.02f, -.34f, -.55f }, (v3_t){ -.02f, -.78f, -1.15f }, (v3_t){ -.02f, -.78f, -1.4f }, (v3_t){ -.02f, -.3f, -1.15f }, .04f, 0xff6a3c);
    } else {
        const bool cop = kind == COP;
        const uint32_t a1 = cop ? 0xdfe8f5 : 0x4a4454, a2 = cop ? 0x2f6fe0 : 0xd42a3c, a3 = cop ? 0x8fb8ff : 0xffb020;
        const ring_t BODY[] = { { -1.1f, .3f, .2f, 0, a2 }, { -.8f, .4f, .28f, 0, a1 }, { .4f, .28f, .22f, 0, a2 }, { .6f, .25f, .2f, 0, a1 }, { 1.8f, .02f, .03f, .05f, 0 } };
        const ring_t CAB[] = { { -.3f, .03f, .03f, -.26f, a3 }, { 0, .15f, .14f, -.2f, a3 }, { .6f, .02f, .02f, -.14f, 0 } };
        tube(BODY, 5, 0, 6, (cop ? 0x9fd0ff : 0xff8a60) | LIT); tube(CAB, 3, 0, 6, a3);
        for (int s = -1; s < 2; s += 2) {
            plate((v3_t){ s * .3f, 0, .2f }, (v3_t){ s * 1.4f, cop ? .05f : .3f, cop ? -.5f : .75f }, (v3_t){ s * 1.4f, cop ? .05f : .3f, -1 }, (v3_t){ s * .3f, 0, -.9f }, .08f, a1);
            plate((v3_t){ s * 1.36f, cop ? -.3f : .1f, cop ? -.5f : .95f }, (v3_t){ s * 1.46f, cop ? -.3f : .1f, cop ? -.5f : .95f }, (v3_t){ s * 1.46f, cop ? .3f : .45f, -1.2f }, (v3_t){ s * 1.36f, cop ? .3f : .45f, -1.2f }, .1f, a2);
        }
        jet[jets++] = (v3_t){ 0, 0, -1.1f }; fire = cop ? 0x70b0ff : 0xff5a40;
    }
    for (int i = 0; i < jets; i++) jet[i] = flat(jet[i]);
    // to its own size
    const int W = w * 2;
    for (int j = 0; j < h; j++) {
        const uint16_t *d = depth + j * 2 * W, *c = paint_ + j * 2 * W;
        uint8_t *o = done + j * w * 3;
        for (int i = 0; i < w; i++, d += 2, c += 2, o += 3) {
            if ((d[0] & d[1] & d[W] & d[W + 1]) == 0xFFFF) { o[2] = 0; continue; }
            int r = 0, g = 0, b = 0, n = 0;
            for (int q = 0; q < 4; q++) { const int at = (q & 1) + (q >> 1) * W; if (d[at] == 0xFFFF) continue; const uint16_t p = c[at]; r += p >> 11; g += p >> 5 & 63; b += p & 31; n++; }
            const uint16_t p = (r + n / 2) / n << 11 | (g + n / 2) / n << 5 | (b + n / 2) / n;
            o[0] = p & 255; o[1] = p >> 8; o[2] = n;
        }
    }
    thing_t *t = put(SHIP, ship.x, ship.y, ship.x + w, ship.y + h);
    if (t) t->s = 0;
    for (int i = 0; i < jets && flame > 0; i++) {
        const float X = ship.x + jet[i].x / 2, Y = ship.y + jet[i].y / 2;
        art_glow(X, Y, size * .17f * (.8f + flame * .4f), 0xffe8c8, .9f * flame); art_glow(X, Y, size * .42f * (.8f + flame * .4f), fire, .75f * flame);
    }
}

/* ---------- drawing, on both cores at once ---------- */
static APP_HOT void draw_ball(const thing_t *t, uint16_t *px, int stride, rect_t c)
{
    const uint8_t *pal = art + AT_WORLDS + t->a * (2048 + TEX_W * TEX_H), *tex = pal + 2048;
    const float R = t->r, i_ = 1 / R, lx = t->s, ly = t->t, lz = sqrtf(MAX(.02f, 1 - lx * lx - ly * ly));
    const bool rings = t->a == GOLIATH;
    const float ang = rings ? -.34f : -.2f - .05f * t->a, ca = cosf(ang), sa = sinf(ang);
    const uint32_t air = WORLD[t->a].tint;
    const int ar = R_(air), ag = G_(air), ab = B_(air), shift = (int)(t->u * TEX_W * 256);
    const float thick = t->a == KNOT ? .02f : t->a == NOVUM || t->a == LUMEN ? .26f : .18f, out2 = HALO * HALO;
    for (int y = c.y0; y < c.y1; y++) {
        const float dy = (y + .5f - t->y) * i_, dy2 = dy * dy;
        uint16_t *o = px + y * stride;
        int x0 = c.x0, x1 = c.x1;
        if (!rings) { const float w = out2 - dy2; if (w <= 0) continue; const float q = sqrtf(w) * R; x0 = MAX(x0, (int)(t->x - q)); x1 = MIN(x1, (int)(t->x + q) + 1); }
        float dx = (x0 + .5f - t->x) * i_;
        for (int x = x0; x < x1; x++, dx += i_) {
            const float r2 = dx * dx + dy2, u = dx * ca + dy * sa, v = dy * ca - dx * sa;
            const int q = BAY[(y & 3) << 2 | (x & 3)];
            float cover = (1 - r2) * R * .5f + .5f;
            int ring = 0, rr = 0;
            if (rings) { // around it, seen from a little above
                const float w = v * 3.9f, d2 = u * u + w * w;
                if (d2 > 1.69f && d2 < 4.7f && !(v < 0 && r2 < 1)) {
                    const float d = sqrtf(d2), e = (d - 1.3f) * 1.15f;
                    const int n = (int)(e * 64) & 63;
                    ring = (int)(150 * MIN(1, MIN(e * 9, (1 - e) * 9)) * (.6f + .4f * ((n * 37 >> 3 & 7) / 7.f)));
                    if (e > .56f && e < .64f) ring = ring / 6;
                    const float side = u * ly - w * lx * .5f, away = u * lx + w * ly;
                    if (away < 0 && side * side < .8f) ring = ring / 4; // the shadow of the world
                    rr = 190 + (n & 31);
                }
            }
            if (cover <= 0 || r2 >= 1.0f) {
                if (r2 < out2 && t->a != KNOT) { // the air shines a little past the edge
                    const float e = (HALO * HALO - r2) / (HALO * HALO - 1), l = dx * lx + dy * ly + .3f;
                    if (l > 0) { const int k = (int)(e * e * MIN(l, 1) * 110); o[x] = add(o[x], ar * k >> 8, ag * k >> 8, ab * k >> 8, q); }
                }
                if (ring > 0) { const int k = 256 - ring; const uint16_t p = o[x]; o[x] = pack(((p >> 11 << 3) * k + rr * ring) >> 8, ((p >> 5 & 63) * 4 * k + rr * 220 / 256 * ring) >> 8, ((p & 31) * 8 * k + rr * 170 / 256 * ring) >> 8, q); }
                continue;
            }
            const float z = ROOT[(int)((1 - r2) * 512)] * (1 / 255.f);
            const int cl = ROOT[(int)((1 - MIN(v * v, 1)) * 512)];
            const float w = u * 255.f / (cl ? cl : 1);
            const int lon = ASIN[(int)(CLAMP(w, -1, 1) * 512) + 512], lat = ASIN[(int)(CLAMP(v, -1, 1) * 512) + 512];
            int tu = ((lon * (TEX_W / 2) + q * 14 + shift) >> 8), tv = (lat * TEX_H + q * 14) >> 8;
            if (tu >= TEX_W) tu -= TEX_W;
            if (tu >= TEX_W) tu -= TEX_W;
            if (tv >= TEX_H) tv = TEX_H - 1;
            const uint8_t *p = pal + tex[tv * TEX_W + tu] * 8;
            float l = dx * lx + dy * ly + z * lz;
            l = l * 1.25f + .06f; l = l < 0 ? 0 : l > 1 ? 1 : l;
            const int s = (int)(l * (.5f + .5f * z) * 285) + 6, n = (int)((1 - l) * 256);
            const float rim = 1 - z, a = rim * rim * (thick + rim * .6f) * (l + .04f);
            const int k = t->a == KNOT ? 0 : (int)(a * 256);
            int cr = (p[0] * s >> 8) + (p[4] * n >> 8) + (ar * k >> 8), cg = (p[1] * s >> 8) + (p[5] * n >> 8) + (ag * k >> 8), cb = (p[2] * s >> 8) + (p[6] * n >> 8) + (ab * k >> 8);
            if (ring > 0) { const int f = 256 - ring; cr = (cr * f + rr * ring) >> 8; cg = (cg * f + rr * 220 / 256 * ring) >> 8; cb = (cb * f + rr * 170 / 256 * ring) >> 8; }
            if (cover < 1) { const int f = (int)(cover * 256), g = 256 - f; const uint16_t b = o[x]; cr = (cr * f + (b >> 11 << 3) * g) >> 8; cg = (cg * f + (b >> 5 & 63) * 4 * g) >> 8; cb = (cb * f + (b & 31) * 8 * g) >> 8; }
            o[x] = pack(cr, cg, cb, q);
        }
    }
}
static APP_HOT void draw_rock(const thing_t *t, uint16_t *px, int stride, rect_t c)
{
    const uint8_t *img = art + AT_ROCKS + t->a * ROCK_W * ROCK_W;
    const float k = ROCK_W / (t->r * 2);
    const int step = (int)(k * 4096), light = (int)(t->s * 256), smooth = k < 1;
    for (int y = c.y0; y < c.y1; y++) {
        const int v = (int)((y + .5f - t->y + t->r) * k * 4096) - (smooth ? 2048 : 0);
        if (v < 0 || v >> 12 >= ROCK_W - 1) continue;
        const uint8_t *s = img + (v >> 12) * ROCK_W;
        int u = (int)((c.x0 + .5f - t->x + t->r) * k * 4096) - (smooth ? 2048 : 0);
        uint16_t *o = px + y * stride;
        for (int x = c.x0; x < c.x1; x++, u += step) {
            if (u < 0 || u >> 12 >= ROCK_W - 1) continue;
            const uint8_t *p = s + (u >> 12);
            int l, a; // light 0 to 31 and cover 0 to 7, times 256
            if (smooth) { const int f = u >> 8 & 15, g = v >> 8 & 15, A = (16 - f) * (16 - g), B = f * (16 - g), C = (16 - f) * g, D = f * g; if (!(p[0] | p[1] | p[ROCK_W] | p[ROCK_W + 1])) continue; l = (p[0] >> 3) * A + (p[1] >> 3) * B + (p[ROCK_W] >> 3) * C + (p[ROCK_W + 1] >> 3) * D; a = (p[0] & 7) * A + (p[1] & 7) * B + (p[ROCK_W] & 7) * C + (p[ROCK_W + 1] & 7) * D; }
            else { if (!*p) continue; l = *p >> 3 << 8; a = (*p & 7) << 8; }
            l = l * light >> 13; // 0 to 255
            a = a >= 1750 ? 256 : a >> 3;
            const int q = BAY[(y & 3) << 2 | (x & 3)];
            const uint16_t b = o[x]; const int g = 256 - a;
            o[x] = pack((l * 236 / 256 * a + (b >> 11 << 3) * g) >> 8, (l * 214 / 256 * a + (b >> 5 & 63) * 4 * g) >> 8, (l * 200 / 256 * a + (b & 31) * 8 * g) >> 8, q);
        }
    }
}
static APP_HOT void draw_glow(const thing_t *t, uint16_t *px, int stride, rect_t c)
{
    const float i2 = 1 / (t->r * t->r);
    const int r = R_(t->rgb), g = G_(t->rgb), b = B_(t->rgb);
    for (int y = c.y0; y < c.y1; y++) {
        const float dy = y + .5f - t->y; uint16_t *o = px + y * stride;
        for (int x = c.x0; x < c.x1; x++) {
            const float dx = x + .5f - t->x; float e = 1 - (dx * dx + dy * dy) * i2;
            if (e <= 0) continue;
            e *= e; const int k = (int)(e * e * t->s * 256);
            if (k > 2) o[x] = add(o[x], r * k >> 8, g * k >> 8, b * k >> 8, BAY[(y & 3) << 2 | (x & 3)]);
        }
    }
}
static APP_HOT void draw_line(const thing_t *t, uint16_t *px, int stride, rect_t c)
{
    const float X = t->t - t->x, Y = t->u - t->y, l2 = 1 / MAX(X * X + Y * Y, .01f), w = 1 / t->r;
    const int r = R_(t->rgb), g = G_(t->rgb), b = B_(t->rgb);
    for (int y = c.y0; y < c.y1; y++) {
        const float dy = y + .5f - t->y; uint16_t *o = px + y * stride;
        int x0 = c.x0, x1 = c.x1;
        if (fabsf(Y) > 1) { const float a = t->x + X * (dy - t->r) / Y, e = t->x + X * (dy + t->r) / Y; x0 = MAX(x0, (int)(MIN(a, e) - t->r) - 1); x1 = MIN(x1, (int)(MAX(a, e) + t->r) + 2); }
        for (int x = x0; x < x1; x++) {
            const float dx = x + .5f - t->x; float k = (dx * X + dy * Y) * l2;
            k = k < 0 ? 0 : k > 1 ? 1 : k;
            const float ex = dx - X * k, ey = dy - Y * k; float e = 1 - (ex * ex + ey * ey) * w * w;
            if (e <= 0) continue;
            const int s = (int)(e * t->s * (.15f + .85f * k) * 256); // brighter to its second end
            o[x] = add(o[x], r * s >> 8, g * s >> 8, b * s >> 8, 7);
        }
    }
}
static APP_HOT void draw_ship(uint16_t *px, int stride, rect_t c)
{
    for (int y = c.y0; y < c.y1; y++) {
        const uint8_t *s = done + ((y - ship.y) * ship.w + c.x0 - ship.x) * 3; uint16_t *o = px + y * stride;
        for (int x = c.x0; x < c.x1; x++, s += 3) {
            if (!s[2]) continue;
            const uint16_t p = s[0] | s[1] << 8;
            if (s[2] == 4) { o[x] = p; continue; }
            const int a = s[2], b = 4 - a; const uint16_t d = o[x];
            o[x] = ((p >> 11) * a + (d >> 11) * b) >> 2 << 11 | ((p >> 5 & 63) * a + (d >> 5 & 63) * b) >> 2 << 5 | ((p & 31) * a + (d & 31) * b) >> 2;
        }
    }
}
void art_draw(uint16_t *px, int stride, rect_t c)
{
    for (int y = c.y0; y < c.y1; y++) { if (sky) memcpy(px + y * stride + c.x0, sky + y * SCR_W + c.x0, (c.x1 - c.x0) * 2); else memset(px + y * stride + c.x0, 0, (c.x1 - c.x0) * 2); }
    if (!sky) return;
    for (int i = 0; i < count; i++) {
        const thing_t *t = &list[i];
        const rect_t r = { MAX(c.x0, t->b.x0), MAX(c.y0, t->b.y0), MIN(c.x1, t->b.x1), MIN(c.y1, t->b.y1) };
        if (r.x0 >= r.x1 || r.y0 >= r.y1) continue;
        switch (t->what) {
        case BALL: draw_ball(t, px, stride, r); break;
        case ROCK: draw_rock(t, px, stride, r); break;
        case GLOW: draw_glow(t, px, stride, r); break;
        case LINE: draw_line(t, px, stride, r); break;
        case SHIP: draw_ship(px, stride, r); break;
        }
    }
}
static bool near(rect_t a, rect_t b) { return a.x0 <= b.x1 + 8 && b.x0 <= a.x1 + 8 && a.y0 <= b.y1 + 8 && b.y0 <= a.y1 + 8; }
int art_changed(rect_t *out)
{
    int n = 0;
    bool full = all;
    all = false;
    static rect_t is[THINGS]; int nis = 0;
    for (int i = 0; i < count; i++) if (list[i].moves) is[nis++] = list[i].b;
    for (int i = 0; i < nis + nwas && !full; i++) {
        rect_t r = i < nis ? is[i] : was[i - nis];
        for (int k = 0; k < n; k++) if (near(r, out[k])) { r = (rect_t){ MIN(r.x0, out[k].x0), MIN(r.y0, out[k].y0), MAX(r.x1, out[k].x1), MAX(r.y1, out[k].y1) }; out[k] = out[--n]; k = -1; }
        if (n == APP_MAX_RECTS) full = true; else out[n++] = r;
    }
    memcpy(was, is, nis * sizeof *is); nwas = nis;
    if (full) { out[0] = (rect_t){ 0, 0, SCR_W, SCR_H }; return 1; }
    return n;
}
