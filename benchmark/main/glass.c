#include "glass.h"
#include <math.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_cpu.h"
#define CYCLES() esp_cpu_get_cycle_count()
#else
#define CYCLES() 0u
#define IRAM_ATTR
#define DRAM_ATTR
#endif
#define HOT IRAM_ATTR __attribute__((optimize("O3")))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// d (distance from the edge, in quarter pixels) to lens strength. Kept in internal RAM.
typedef struct { uint8_t disp, sharp, keep, glow, spec; } rim_t; // disp in px, others 0..255
static DRAM_ATTR rim_t rim[BEZEL * 4 + 4];

static void corner_tables(void);
static void lens_tables(void);
void glass_init(void)
{
    corner_tables();
    lens_tables();
    for (int i = 0; i < BEZEL * 4 + 4; i++) {
        float d = i / 4.0f, e = fmaxf(0, 1 - d / BEZEL);
        rim[i].disp = (uint8_t)(30 * e * e + .5f);
        rim[i].sharp = (uint8_t)(e * .75f * 255);
        rim[i].keep = (uint8_t)(e * .35f * 255);
        rim[i].glow = (uint8_t)(e * e * e * .13f * 255);
        rim[i].spec = d < 2.2f ? (uint8_t)(fmaxf(0, 1 - fabsf(d - .8f) / 1.6f) * 255) : 0;
    }
}

// Two-channel-at-once blend with 5-bit alpha (0..32).
static inline uint16_t blend(uint16_t dst, uint32_t src_spread, uint32_t a)
{
    uint32_t d = (dst | (uint32_t)dst << 16) & 0x07E0F81F;
    d = (d + (((src_spread - d) * a) >> 5)) & 0x07E0F81F;
    return (uint16_t)(d | d >> 16);
}
static inline uint32_t spread(uint16_t c) { return (c | (uint32_t)c << 16) & 0x07E0F81F; }
static inline uint16_t rgb565(int r, int g, int b) { return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }

HOT void swap_bytes(uint16_t *px, int n)
{
#ifdef ESP_PLATFORM // vector unit: split 32 bytes into even and odd, then interleave them the other way round
    int blocks = (n + 15) >> 4;
    uint16_t *in = px;
    if (blocks <= 0) return;
    __asm__ volatile(
        "1:\n"
        "ee.vld.128.ip q0, %[in], 16\n"
        "ee.vld.128.ip q1, %[in], 16\n"
        "ee.vunzip.8 q0, q1\n"
        "ee.vzip.8 q1, q0\n"
        "ee.vst.128.ip q1, %[out], 16\n"
        "ee.vst.128.ip q0, %[out], 16\n"
        "addi %[n], %[n], -1\n"
        "bnez %[n], 1b\n"
        : [in] "+a"(in), [out] "+a"(px), [n] "+a"(blocks) : : "memory");
#else
    for (int i = 0; i < n; i++) px[i] = (uint16_t)(px[i] << 8 | px[i] >> 8);
#endif
}

HOT void draw_wall(const scene_t *s, const strip_t *d)
{
    int w = d->r.x1 - d->r.x0;
    for (int y = d->r.y0; y < d->r.y1; y++)
        memcpy(d->px + (y - d->r.y0) * d->stride, s->wall + y * SCR_W + d->r.x0, w * 2);
}

// 65536 / sqrt(16 i + 8): distances in the corners without a square root. Covers radii up to 57 px.
#define INV_N 3264
static DRAM_ATTR uint16_t inv_tab[INV_N];
#define MASK2 0x07E0F81Fu
#define HALF2 (16u << 21 | 16u << 11 | 16u) // rounds a value held in 1/32 steps
static inline uint16_t pack(uint32_t v) { v = (v >> 5) & MASK2; return (uint16_t)(v | v >> 16); }

HOT void mix_plain(uint16_t *o, const uint16_t *a, uint32_t s1, const uint16_t *b, uint32_t s2, uint32_t k32, int n)
{
    if (b) for (int i = 0; i < n; i++) o[i] = pack(spread(a[i]) * s1 + spread(b[i]) * s2 + k32);
    else for (int i = 0; i < n; i++) o[i] = pack(spread(a[i]) * s1 + k32);
}

HOT void mix_run(uint16_t *o, const uint16_t *a, uint32_t s1, const uint16_t *b, uint32_t s2, uint32_t k32, int n)
{
#ifdef ESP_PLATFORM // eight pixels at a time; o is brought to a 16-byte boundary first, a and b may sit anywhere
    if (n >= 24) {
        int head = (int)(-((uintptr_t)o >> 1) & 7), blocks = (n - head) >> 3;
        mix_plain(o, a, s1, b, s2, k32, head);
        o += head; a += head; n -= head + blocks * 8;
        // Each channel is held in 1/32 steps, shifted up as far as a signed 16-bit value allows, so nothing is lost.
        const uint16_t c[9] = { (uint16_t)s1, (uint16_t)s2, 0xF800, (uint16_t)((k32 >> 11 & 0x3FF) << 5), 128, 0x07E0, (uint16_t)(k32 >> 21 << 4), 0x001F, (uint16_t)(k32 & 0x7FF) };
        const uint16_t *cp = c;
        if (b) {
            b += head;
            __asm__ volatile(
                "ee.vldbc.16.ip q6, %[c], 2\n"
                "ee.vldbc.16.ip q7, %[c], 2\n"
                "1:\n"
                "ee.ld.128.usar.ip q0, %[a], 16\n"
                "ee.vld.128.ip q1, %[a], 0\n"
                "ee.src.q q0, q0, q1\n"
                "ee.ld.128.usar.ip q1, %[b], 16\n"
                "ee.vld.128.ip q3, %[b], 0\n"
                "ee.src.q q1, q1, q3\n"
                "ssai 6\n" // red
                "ee.vldbc.16.ip q3, %[c], 2\n"
                "ee.andq q4, q0, q3\n"
                "ee.andq q5, q1, q3\n"
                "ee.vmul.u16 q4, q4, q6\n"
                "ee.vmul.u16 q5, q5, q7\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ee.vldbc.16.ip q5, %[c], 2\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ee.vldbc.16.ip q5, %[c], 2\n"
                "ee.vmul.u16 q4, q4, q5\n" // doubles it: x * 128 >> 6
                "ee.andq q2, q4, q3\n"
                "ssai 1\n" // green
                "ee.vldbc.16.ip q3, %[c], 2\n"
                "ee.andq q4, q0, q3\n"
                "ee.andq q5, q1, q3\n"
                "ee.vmul.u16 q4, q4, q6\n"
                "ee.vmul.u16 q5, q5, q7\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ee.vldbc.16.ip q5, %[c], 2\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ssai 4\n"
                "ee.vsr.32 q4, q4\n"
                "ee.andq q4, q4, q3\n"
                "ee.orq q2, q2, q4\n"
                "ssai 0\n" // blue
                "ee.vldbc.16.ip q3, %[c], 2\n"
                "ee.andq q4, q0, q3\n"
                "ee.andq q5, q1, q3\n"
                "ee.vmul.u16 q4, q4, q6\n"
                "ee.vmul.u16 q5, q5, q7\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ee.vldbc.16.ip q5, %[c], 2\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ssai 5\n"
                "ee.vsr.32 q4, q4\n"
                "ee.andq q4, q4, q3\n"
                "ee.orq q2, q2, q4\n"
                "addi %[c], %[c], -14\n"
                "ee.vst.128.ip q2, %[o], 16\n"
                "addi %[n], %[n], -1\n"
                "bnez %[n], 1b\n"
                : [o] "+a"(o), [a] "+a"(a), [b] "+a"(b), [c] "+a"(cp), [n] "+a"(blocks) : : "memory");
        } else {
            __asm__ volatile(
                "ee.vldbc.16.ip q6, %[c], 4\n"
                "1:\n"
                "ee.ld.128.usar.ip q0, %[a], 16\n"
                "ee.vld.128.ip q1, %[a], 0\n"
                "ee.src.q q0, q0, q1\n"
                "ssai 6\n"
                "ee.vldbc.16.ip q3, %[c], 2\n"
                "ee.andq q4, q0, q3\n"
                "ee.vmul.u16 q4, q4, q6\n"
                "ee.vldbc.16.ip q5, %[c], 2\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ee.vldbc.16.ip q5, %[c], 2\n"
                "ee.vmul.u16 q4, q4, q5\n"
                "ee.andq q2, q4, q3\n"
                "ssai 1\n"
                "ee.vldbc.16.ip q3, %[c], 2\n"
                "ee.andq q4, q0, q3\n"
                "ee.vmul.u16 q4, q4, q6\n"
                "ee.vldbc.16.ip q5, %[c], 2\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ssai 4\n"
                "ee.vsr.32 q4, q4\n"
                "ee.andq q4, q4, q3\n"
                "ee.orq q2, q2, q4\n"
                "ssai 0\n"
                "ee.vldbc.16.ip q3, %[c], 2\n"
                "ee.andq q4, q0, q3\n"
                "ee.vmul.u16 q4, q4, q6\n"
                "ee.vldbc.16.ip q5, %[c], 2\n"
                "ee.vadds.s16 q4, q4, q5\n"
                "ssai 5\n"
                "ee.vsr.32 q4, q4\n"
                "ee.andq q4, q4, q3\n"
                "ee.orq q2, q2, q4\n"
                "addi %[c], %[c], -14\n"
                "ee.vst.128.ip q2, %[o], 16\n"
                "addi %[n], %[n], -1\n"
                "bnez %[n], 1b\n"
                : [o] "+a"(o), [a] "+a"(a), [c] "+a"(cp), [n] "+a"(blocks) : : "memory");
        }
    }
#endif
    mix_plain(o, a, s1, b, s2, k32, n);
}

static void corner_tables(void)
{
    for (int i = 0; i < INV_N; i++) inv_tab[i] = (uint16_t)fminf(65535, 65536 / sqrtf(i * 16 + 8));
}

uint32_t frost_key(const op_t *op) { return (uint32_t)op->alpha << 24 | op->r << 16 | op->g << 8 | op->bl; }

void frost_bake(const scene_t *s, const op_t *op, uint16_t *out)
{
    int a = op->alpha, q = 255 - a;
    uint16_t rt[32], gt[64], bt[32];
    for (int i = 0; i < 64; i++) {
        int v = i * 255 / 31, w = i * 255 / 63;
        if (i < 32) rt[i] = (uint16_t)(((v * q + op->r * a) / 255 * 31 + 127) / 255 << 11);
        if (i < 32) bt[i] = (uint16_t)(((v * q + op->bl * a) / 255 * 31 + 127) / 255);
        gt[i] = (uint16_t)(((w * q + op->g * a) / 255 * 63 + 127) / 255 << 5);
    }
    for (int i = 0; i < SCR_W * SCR_H; i++) { uint16_t p = s->blur[i]; out[i] = rt[p >> 11] | gt[(p >> 5) & 63] | bt[p & 31]; }
}

// Light on glass at depth m, facing the light by ld (256 = fully). 0..256.
static inline int shine(const rim_t *m, int ld)
{
    int l2 = (ld * ld) >> 8, g = ((m->glow * (256 + ld)) >> 8) + ((m->spec * (ld > 0 ? l2 * 218 : l2 * 108)) >> 16);
    return g > 255 ? 256 : g;
}
// Weights for blur, wallpaper and the constant part of one edge pixel.
static inline __attribute__((always_inline)) uint32_t weigh(const look_t *k, const rim_t *m, int alpha, int ld, uint32_t *s1, uint32_t *s2)
{
    int keep = 256 - alpha + ((alpha * m->keep) >> 8), g = shine(m, ld), rest = 256 - g;
    int c = keep * rest, w = (c >> 8) * m->sharp, t = ((256 - keep) * rest) >> 8; // t: share of the tint colour
    *s2 = (uint32_t)(w + 1024) >> 11;
    *s1 = ((uint32_t)(c + 1024) >> 11) - *s2;
    int white = 992 * g; // 31 * 32
    return (uint32_t)((k->tg * t + 2 * white + 32 * g) >> 8) << 21 | (uint32_t)((k->tr * t + white) >> 8) << 11 | (uint32_t)((k->tb * t + white) >> 8);
}

static const look_t *get_look(const scene_t *s, const frame_t *f, const op_t *op, tint_t *t)
{
    uint32_t key = frost_key(op);
    for (int i = 0; i < 4; i++) if (t->look[i].key == key && t->look[i].lx == f->lx && t->look[i].ly == f->ly) return &t->look[i];
    look_t *k = &t->look[t->next];
    t->next = (t->next + 1) & 3;
    k->key = key; k->lx = f->lx; k->ly = f->ly;
    k->tr = op->r * 992 / 255; k->tg = op->g * 2016 / 255; k->tb = op->bl * 992 / 255;
    k->frost = 0;
    for (int i = 0; i < MAX_FROST; i++) if (s->frost[i].key == key) k->frost = s->frost[i].img;
    const float facing[4] = { -f->lx, f->lx, -f->ly, f->ly };
    for (int e = 0; e < 4; e++) for (int i = 0; i < BEZEL * 2 + 2; i++) { // depth in half pixels, from -0.5
        int dq = i * 2 - 2;
        const rim_t *m = &rim[dq < 0 ? 0 : dq];
        uint32_t s1, s2, c = weigh(k, m, op->alpha, (int)(facing[e] * 256), &s1, &s2);
        k->e[e][i] = (edge_t){ c, (uint8_t)s1, (uint8_t)s2, m->disp, (uint8_t)(dq < 0 ? 0 : dq < 2 ? 16 : 32) };
    }
    return k;
}

// First pixel whose centre is at or right of q (quarter pixels).
static inline int px_at(int q) { return (q + 1) >> 2; }

typedef struct { const scene_t *s; const look_t *k; const corner_t *map; const uint16_t *fr, *wl; uint16_t *o; int y, alpha, R, B, lx, ly; } row_t;

static inline __attribute__((always_inline)) void inside(const row_t *r, int x, int end)
{
    if (end > x) memcpy(r->o + x, r->k->frost + r->y * SCR_W + x, (size_t)(end - x) * 2);
}
// Left or right edge: every column has its own depth, the row is shared.
static inline __attribute__((always_inline)) void side(const row_t *r, const edge_t *e, int x, int end, int q0, int sign)
{
    for (; x < end; x++) {
        int dq = sign < 0 ? x * 4 + 2 - q0 : q0 - x * 4 - 2;
        if (dq < 0) continue;
        const edge_t *g = &e[(dq + 2) >> 1];
        int sx = clampi(x - sign * g->disp, 0, SCR_W - 1);
        uint16_t c = pack(spread(r->fr[sx]) * g->s1 + spread(r->wl[sx]) * g->s2 + g->k32);
        r->o[x] = g->cover == 32 ? c : blend(r->o[x], spread(c), g->cover);
    }
}
static inline __attribute__((always_inline)) void corner(const row_t *r, int x, int end, int cx, int nx, int ay, int ny)
{
    int ay2 = ay * ay;
    for (; x < end; x++) {
        int ax = nx < 0 ? cx - x * 4 - 2 : x * 4 + 2 - cx, l2 = ax * ax + ay2, i = l2 >> 4;
        int inv = inv_tab[i < INV_N ? i : INV_N - 1], l = (l2 * inv + 32768) >> 16, dq = r->R - l;
        if (dq <= -2) continue;
        const rim_t *m = &rim[dq < 0 ? 0 : dq > BEZEL * 4 ? BEZEL * 4 : dq];
        int vx = nx * ((ax * inv) >> 8), vy = ny * ((ay * inv) >> 8), ld = (vx * r->lx + vy * r->ly) >> 8;
        int sx = clampi(x - ((vx * m->disp) >> 8), 0, SCR_W - 1), sy = clampi(r->y - ((vy * m->disp) >> 8), 0, SCR_H - 1), j = sy * SCR_W + sx;
        uint32_t s1, s2, k = weigh(r->k, m, r->alpha, ld, &s1, &s2);
        uint16_t c = pack(spread(r->s->blur[j]) * s1 + spread(r->s->wall[j]) * s2 + k);
        r->o[x] = dq < 2 ? blend(r->o[x], spread(c), (uint32_t)(dq + 2) * 8) : c;
    }
}

static inline __attribute__((always_inline)) void cached_corner(const row_t *r, const cell_t *c, int x, int end, int step)
{
    const uint16_t *fr = r->fr, *wl = r->wl;
    for (; x < end; x++, c += step) {
        uint32_t w = c->w;
        const int j = x + c->off;
        uint16_t p = pack(spread(fr[j]) * (w & 63) + spread(wl[j]) * (w >> 6 & 31) + c->k32);
        r->o[x] = w >> 11 == 4 ? p : blend(r->o[x], spread(p), (w >> 11) * 8);
    }
}

HOT static void draw_glass(const scene_t *s, const frame_t *f, const op_t *op, const strip_t *d, tint_t *t, rect_t c)
{
    // geometry in quarter pixels, measured at pixel centres
    int X0 = op->p[0] * 2, Y0 = op->p[1] * 2, X1 = X0 + op->p[2] * 2, Y1 = Y0 + op->p[3] * 2;
    int R = MIN(op->p[4] * 2, MIN(X1 - X0, Y1 - Y0) / 2), B = MIN(BEZEL * 4, R);
    row_t r = { .s = s, .k = get_look(s, f, op, t), .alpha = op->alpha, .R = R, .B = B, .lx = (int)(f->lx * 256), .ly = (int)(f->ly * 256) };
    const corner_t *map = 0;
    const uint16_t *edge[2] = { 0, 0 };
    // The caches are laid out for whole pixels, and a corner's samples (up to 30 px further in) must stay on the screen.
    bool rest = f->lx == s->lx && f->ly == s->ly && !((X0 | Y0 | X1 | Y1 | R) & 3);
    if (rest) for (int i = 0; i < s->nside; i++) if (s->side[i].key == r.k->key && s->side[i].x == (s->side[i].right ? X1 >> 2 : X0 >> 2)) edge[s->side[i].right] = s->side[i].img;
    if (rest && (X0 + R) / 4 + 30 <= SCR_W && (X1 - R) / 4 >= 30)
        for (int i = 0; i < s->ncorner; i++) if (s->corner[i]->key == r.k->key && s->corner[i]->R == R >> 2) { map = s->corner[i]; break; }
    int rin2 = (R - B) * (R - B), rout2 = (R + 2) * (R + 2), CL = X0 + R, CR = X1 - R;
#define LO(q) MAX(c.x0, px_at(q))
#define HI(q) MIN(c.x1, px_at(q))
    for (int y = c.y0; y < c.y1; y++) {
        int qy = y * 4 + 2, dt = qy - Y0, db = Y1 - qy, dv = MIN(dt, db), ny = dt < db ? -1 : 1, ay = R - dv;
        if (dv <= -2) continue;
        r.y = y;
        r.o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        r.fr = s->blur + y * SCR_W;
        r.wl = s->wall + y * SCR_W;
        if (ay <= 0) {
            if (edge[0] && B == BEZEL * 4) { int x = LO(X0), e = HI(X0 + B); if (x < e) memcpy(r.o + x, edge[0] + y * BEZEL + x - (X0 >> 2), (size_t)(e - x) * 2); }
            else side(&r, r.k->e[0], LO(X0), HI(X0 + B), X0, -1);
            inside(&r, LO(X0 + B), HI(X1 - B));
            if (edge[1] && B == BEZEL * 4) { int x = LO(X1 - B), e = HI(X1); if (x < e) memcpy(r.o + x, edge[1] + y * BEZEL + x - ((X1 - B) >> 2), (size_t)(e - x) * 2); }
            else side(&r, r.k->e[1], LO(X1 - B), HI(X1), X1, 1);
            continue;
        }
        r.map = map && (ny < 0 ? y + 30 < SCR_H : y >= 30) ? map : 0;
        if (r.map) {
            const corner_t *m = r.map;
            int j = dv >> 2, a = (X0 >> 2) + m->first[j], b = a + m->n[j], e2 = (X1 >> 2) - m->first[j], e1 = e2 - m->n[j], q = ny < 0 ? 0 : 2, x = MAX(c.x0, a);
            cached_corner(&r, m->cell[q] + m->start[j] + x - a, x, MIN(c.x1, b), 1);
            x = MAX(c.x0, e1);
            cached_corner(&r, m->cell[q + 1] + m->start[j] + e2 - 1 - x, x, MIN(c.x1, e2), -1);
            if (dv >= B) { inside(&r, MAX(c.x0, b), MIN(c.x1, e1)); continue; }
        }
        int ay2 = ay * ay, out = (int)sqrtf((float)MAX(0, rout2 - ay2)) + 1, in = ay2 < rin2 ? (int)sqrtf((float)(rin2 - ay2)) : 0;
        if (!r.map) corner(&r, LO(CL - out), HI(CL - in), CL, -1, ay, ny);
        if (dv >= B) inside(&r, LO(CL - in), HI(CR + in));
        else if (dv >= 0) { // top or bottom edge: one depth for the whole run
            const edge_t *g = &r.k->e[ny < 0 ? 2 : 3][(dv + 2) >> 1];
            int sy = clampi(y - ny * g->disp, 0, SCR_H - 1), end = HI(CR);
            const uint16_t *fr = s->blur + sy * SCR_W, *wl = s->wall + sy * SCR_W;
            uint32_t s1 = g->s1, s2 = g->s2, k = g->k32;
            if (g->cover == 32) { int x = LO(CL); if (x < end) mix_run(r.o + x, fr + x, s1, wl + x, s2, k, end - x); }
            else for (int x = LO(CL); x < end; x++) r.o[x] = blend(r.o[x], spread(pack(spread(fr[x]) * s1 + spread(wl[x]) * s2 + k)), g->cover);
        }
        if (!r.map) corner(&r, LO(CR + in), HI(CR + out), CR, 1, ay, ny);
    }
}

// Works out one corner of radius R px for the resting light, mirrored into the other three.
static corner_t *corner_bake(const scene_t *s, const frame_t *f, const op_t *op, int R, void *(*alloc)(size_t))
{
    corner_t *m = alloc(sizeof *m);
    if (!m) return 0;
    memset(m, 0, sizeof *m);
    m->key = frost_key(op);
    m->R = R;
    int B = MIN(BEZEL, R) * 4, total = 0, r4 = R * 4;
    for (int j = 0; j < R; j++) { // j rows in from the edge
        int ay = r4 - j * 4 - 2, first = -1, n = 0;
        for (int x = 0; x < R; x++) {
            int ax = r4 - x * 4 - 2, l2 = ax * ax + ay * ay, dq = r4 - ((l2 * inv_tab[MIN(l2 >> 4, INV_N - 1)] + 32768) >> 16);
            if (dq <= -2 || l2 <= (r4 - B) * (r4 - B)) continue;
            if (first < 0) first = x;
            n = x - first + 1;
        }
        m->first[j] = (uint8_t)MAX(first, 0);
        m->n[j] = (uint8_t)n;
        m->start[j] = (uint16_t)total;
        total += n;
    }
    tint_t t = { 0 };
    const look_t *k = get_look(s, f, op, &t);
    int lx = (int)(f->lx * 256), ly = (int)(f->ly * 256);
    for (int q = 0; q < 4; q++) {
        cell_t *c = m->cell[q] = alloc((size_t)total * sizeof(cell_t));
        if (!c) return 0;
        int sx = q & 1 ? 1 : -1, sy = q & 2 ? 1 : -1;
        for (int j = 0; j < R; j++) for (int x = m->first[j]; x < m->first[j] + m->n[j]; x++, c++) {
            int ax = r4 - x * 4 - 2, ay = r4 - j * 4 - 2, l2 = ax * ax + ay * ay, inv = inv_tab[MIN(l2 >> 4, INV_N - 1)], dq = r4 - ((l2 * inv + 32768) >> 16);
            const rim_t *e = &rim[clampi(dq, 0, BEZEL * 4)];
            int vx = sx * ((ax * inv) >> 8), vy = sy * ((ay * inv) >> 8);
            uint32_t s1, s2;
            c->k32 = weigh(k, e, op->alpha, (vx * lx + vy * ly) >> 8, &s1, &s2);
            c->off = (int16_t)(-((vy * e->disp) >> 8) * SCR_W - ((vx * e->disp) >> 8));
            c->w = (uint16_t)(s1 | s2 << 6 | (uint32_t)clampi(dq + 2, 1, 4) << 11);
        }
    }
    return m;
}

HOT static void draw_rr(const op_t *op, const strip_t *d, rect_t c)
{
    int X0 = op->p[0] * 2, Y0 = op->p[1] * 2, X1 = X0 + op->p[2] * 2, Y1 = Y0 + op->p[3] * 2;
    int R = MIN(op->p[4] * 2, MIN(X1 - X0, Y1 - Y0) / 2), a = (op->alpha * 32 + 127) / 255, CL = X0 + R, CR = X1 - R;
    uint16_t col = rgb565(op->r, op->g, op->bl);
    uint32_t sp = spread(col);
    for (int y = c.y0; y < c.y1; y++) {
        uint16_t *o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        int qy = y * 4 + 2, dv = MIN(qy - Y0, Y1 - qy), ay = R - dv, x = c.x0, end = c.x1, run = end, stop = end; // run..stop is fully covered
        if (dv <= -2) continue;
        if (ay > 0) {
            int out2 = (R + 2) * (R + 2) - ay * ay, in2 = (R - 2) * (R - 2) - ay * ay, out = out2 > 0 ? (int)sqrtf((float)out2) + 1 : 0, in = R > 2 && in2 > 0 ? (int)sqrtf((float)in2) - 1 : 0;
            x = LO(CL - out);
            end = HI(CR + out);
            if (dv >= 2) { run = px_at(CL - MAX(in, 0)); stop = px_at(CR + MAX(in, 0)); }
        } else if (dv >= 2) { run = (X0 + 3) >> 2; stop = X1 >> 2; }
        run = MIN(MAX(run, x), end);
        for (;; x++) {
            if (x == run && stop > run) {
                int e = MIN(stop, end);
                if (e > x) {
                    if (a == 32) for (; x < e; x++) o[x] = col;
                    else mix_run(o + x, o + x, 32 - a, 0, 0, sp * a + HALF2, e - x);
                    x = e;
                }
            }
            if (x >= end) break;
            int qx = x * 4 + 2, dh = MIN(qx - X0, X1 - qx), ax = R - dh, q;
            if (ax > 0 && ay > 0) { int l2 = ax * ax + ay * ay; q = l2 >> 4 < INV_N ? R - ((l2 * inv_tab[l2 >> 4] + 32768) >> 16) : R - (int)(sqrtf((float)l2) + .5f); }
            else q = MIN(dh, dv);
            if (q > -2) o[x] = blend(o[x], sp, q >= 2 ? (uint32_t)a : (uint32_t)(a * (q + 2)) >> 2);
        }
    }
}

HOT static void draw_mask(const asset_t *m, const op_t *op, const strip_t *d, rect_t c)
{
    int X = op->p[0] >> 1, Y = op->p[1] >> 1, al = op->alpha + 1;
    uint16_t col = rgb565(op->r, op->g, op->bl);
    uint32_t sp = spread(col);
    for (int y = c.y0; y < c.y1; y++) {
        uint16_t *o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        const uint8_t *a = m->a + (y - Y) * m->w - X;
        for (int x = c.x0; x < c.x1; x++) {
            if (!a[x]) { // step over empty space four pixels at a time
                while (!((uintptr_t)(a + x) & 3) && x + 4 <= c.x1 && !*(const uint32_t *)(a + x)) x += 4;
                if (x >= c.x1 || !a[x]) continue;
            }
            uint32_t v = (a[x] * al + 1024) >> 11;
            o[x] = v >= 32 ? col : blend(o[x], sp, v);
        }
    }
}

HOT static void draw_blit(const asset_t *m, const op_t *op, const strip_t *d, rect_t c)
{
    int X = (op->p[0] + 1) >> 1, Y = (op->p[1] + 1) >> 1, al = op->alpha + 1;
    c.y1 = MIN(c.y1, Y + m->h); c.x1 = MIN(c.x1, X + m->w); c.x0 = MAX(c.x0, X); c.y0 = MAX(c.y0, Y);
    for (int y = c.y0; y < c.y1; y++) {
        uint16_t *o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        const uint8_t *a = m->a + (y - Y) * m->w - X;
        const uint16_t *p = m->rgb + (y - Y) * m->w - X;
        for (int x = c.x0; x < c.x1; x++) {
            if (!((uintptr_t)(a + x) & 3)) {
                int n = x;
                while (n + 4 <= c.x1 && *(const uint32_t *)(a + n) == 0xFFFFFFFF) n += 4;
                if (n > x) { // solid run
                    if (al == 256) memcpy(o + x, p + x, (size_t)(n - x) * 2);
                    else { uint32_t v = (uint32_t)(255 * al + 1024) >> 11; mix_run(o + x, o + x, 32 - v, p + x, v, HALF2, n - x); }
                    x = n;
                    if (x >= c.x1) break;
                }
            }
            if (!a[x]) continue;
            uint32_t v = (a[x] * al + 1024) >> 11;
            o[x] = v >= 32 ? p[x] : blend(o[x], spread(p[x]), v);
        }
    }
}

// Scaled icon, bilinear. Only used while an icon is changing size.
HOT static void draw_sprite(const asset_t *m, const op_t *op, const strip_t *d, rect_t c)
{
    int al = op->alpha + 1, k = (m->w << 17) / op->p[2]; // source step per pixel, 16.16
    int u0 = ((c.x0 * 2 + 1 - op->p[0]) * k >> 1) - 32768, v = ((c.y0 * 2 + 1 - op->p[1]) * k >> 1) - 32768;
    int um = (m->w - 1) * 65536 - 1, vm = (m->h - 1) * 65536 - 1;
    for (int y = c.y0; y < c.y1; y++, v += k) {
        uint16_t *o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        int vv = clampi(v, 0, vm), row = (vv >> 16) * m->w, fv = (vv >> 11) & 31, u = u0;
        const uint16_t *p = m->rgb + row;
        const uint8_t *a = m->a + row;
        for (int x = c.x0; x < c.x1; x++, u += k) {
            int uu = clampi(u, 0, um), i = uu >> 16, fu = (uu >> 11) & 31;
            int a0 = a[i], a1 = a[i + 1], a2 = a[i + m->w], a3 = a[i + m->w + 1];
            if (!(a0 | a1 | a2 | a3)) continue;
            // four weights that always add up to 32
            uint32_t w3 = (uint32_t)(fu * fv + 16) >> 5, w1 = fu - w3, w2 = fv - w3, w0 = 32 - w1 - w2 - w3;
            uint32_t av = 32;
            if ((a0 & a1 & a2 & a3) != 255 || al != 256) {
                av = (((a0 * w0 + a1 * w1 + a2 * w2 + a3 * w3) >> 5) * al + 1024) >> 11;
                if (!av) continue;
            }
            uint16_t q = pack(spread(p[i]) * w0 + spread(p[i + 1]) * w1 + spread(p[i + m->w]) * w2 + spread(p[i + m->w + 1]) * w3 + HALF2);
            o[x] = av >= 32 ? q : blend(o[x], spread(q), av);
        }
    }
}

// Clock digits: thick glass, lit by precomputed surface normals.
HOT static void draw_glyph(const scene_t *s, const frame_t *f, const asset_t *m, const op_t *op, const strip_t *d, rect_t c)
{
    if (f->lx == s->lx && f->ly == s->ly)
        for (int i = 0; i < s->ndigit; i++) if (s->digit[i].asset == op->asset && s->digit[i].x == op->p[0] && s->digit[i].y == op->p[1]) {
            asset_t lit = { m->w, m->h, s->digit[i].img, m->a, 0, 0 };
            draw_blit(&lit, op, d, c);
            return;
        }
    int X = op->p[0] >> 1, Y = op->p[1] >> 1, al = op->alpha + 1, lx = (int)(f->lx * 256), ly = (int)(f->ly * 256);
    // brightness for 65 steps of facing the light, as wallpaper weight + constant
    uint32_t wt[65], kt[65];
    for (int i = 0; i < 65; i++) {
        int ld = (i - 32) * 12, hi = clampi(ld > 0 ? ld * 307 >> 8 : -ld * 51 >> 8, 0, 256), t = 174 + ((hi * 82) >> 8), sh = ld < 0 ? 256 + (ld * 51 >> 8) : 256;
        wt[i] = (uint32_t)((256 - t) * sh + 1024) >> 11;
        uint32_t w = (uint32_t)(t * sh) >> 8;
        kt[i] = (2016 * w >> 8) << 21 | (992 * w >> 8) << 11 | 992 * w >> 8;
    }
    for (int y = c.y0; y < c.y1; y++) {
        uint16_t *o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        int row = (y - Y) * m->w - X;
        const uint8_t *cov = m->a + row;
        const int8_t *nxp = m->nx + row, *nyp = m->ny + row;
        for (int x = c.x0; x < c.x1; x++) {
            int a = cov[x];
            if (!a) {
                while (!((uintptr_t)(cov + x) & 3) && x + 4 <= c.x1 && !*(const uint32_t *)(cov + x)) x += 4;
                if (x >= c.x1 || !(a = cov[x])) continue;
            }
            int nx = nxp[x], ny = nyp[x], i = clampi(((nx * lx + ny * ly) * 21 >> 15) + 32, 0, 64); // 1/12 of a 256 scale
            int sx = clampi(x - ((nx * 26) >> 7), 0, SCR_W - 1), sy = clampi(y - ((ny * 26) >> 7), 0, SCR_H - 1);
            uint16_t q = pack(spread(s->wall[sy * SCR_W + sx]) * wt[i] + kt[i]);
            uint32_t v = (uint32_t)(a * al + 1024) >> 11;
            o[x] = v >= 32 ? q : blend(o[x], spread(q), v);
        }
    }
}

static bool cut(rect_t a, rect_t b, rect_t *o)
{
    *o = (rect_t){ MAX(a.x0, b.x0), MAX(a.y0, b.y0), MIN(a.x1, b.x1), MIN(a.y1, b.y1) };
    return o->x0 < o->x1 && o->y0 < o->y1;
}

void draw_op(const scene_t *s, const frame_t *f, const op_t *op, const strip_t *d, tint_t *t)
{
    rect_t c;
    if (!cut(op->b, d->r, &c)) return;
    switch (op->type) {
    case OP_GLASS: draw_glass(s, f, op, d, t, c); break;
    case OP_RR: draw_rr(op, d, c); break;
    case OP_MASK: draw_mask(&s->assets[op->asset], op, d, c); break;
    case OP_BLIT: draw_blit(&s->assets[op->asset], op, d, c); break;
    case OP_SPRITE: draw_sprite(&s->assets[op->asset], op, d, c); break;
    case OP_GLYPH: draw_glyph(s, f, &s->assets[op->asset], op, d, c); break;
    }
}

// Lens shape by squared distance from the centre, in 1/256 steps.
#define LENS_N 266
static DRAM_ATTR struct { int16_t k; uint8_t pad[2]; float base, gain, inv; } lens_tab[LENS_N]; // k is the zoom, 4096 = none
static void lens_tables(void)
{
    for (int i = 0; i < LENS_N; i++) {
        float q = (i + .5f) / 256, l = sqrtf(q), e = l < .7f ? 0 : (l - .7f) / .3f;
        lens_tab[i].k = (int16_t)((l < .7f ? .84f + .06f * q : .87f - .45f * e * e) * 4096);
        lens_tab[i].base = (.04f + e * .07f) * 32 + .5f;
        lens_tab[i].gain = e * e * e * .75f * 32;
        lens_tab[i].inv = 1 / q;
    }
}

rect_t lens_box(const lens_t *l)
{
    return (rect_t){ l->b.x0 & ~1, l->b.y0 & ~1, (l->b.x1 + 1) & ~1, (l->b.y1 + 1) & ~1 };
}

HOT void draw_lens(const frame_t *f, const uint16_t *src, const strip_t *d)
{
    const lens_t *L = f->lens;
    rect_t B = lens_box(L), c;
    if (!cut(B, d->r, &c)) return;
    int bw = B.x1 - B.x0, bh = B.y1 - B.y0;
    float ix = 1 / L->rx, iy = 1 / L->ry;
    int ux = (int)((L->cx - B.x0) * 256), uy = (int)((L->cy - B.y0) * 256), cx = (int)(L->cx * 256), cy = (int)(L->cy * 256), solid = (int)(L->a * 32 + .5f);
    float fade = 1 - 1.5f / L->rx;
    int rim_i = (int)(fade * fade * 256);
    // The bend changes slowly, so it is worked out every 4th or 8th pixel and interpolated between.
    typedef struct { int i, u, v, g; } bend_t; // i: squared distance, u v: source position, g: whiteness, all x256
#define BEND(b, px) do { \
        int X_ = (px) * 256 + 128 - cx; \
        float dx_ = X_ * (1 / 256.0f) * ix; \
        (b).i = (int)(dx_ * dx_ * 256 + dy2); \
        if ((b).i >= LENS_N) (b).i = LENS_N - 1; \
        int k_ = lens_tab[(b).i].k; \
        (b).u = ux + (X_ * k_ >> 12); (b).v = uy + (Y * k_ >> 12); (b).g = 384; \
        if ((b).i > 125) { \
            float ld_ = dx_ * f->lx + ly, w_ = lens_tab[(b).i].base + lens_tab[(b).i].gain * ld_ * ld_ * lens_tab[(b).i].inv * (ld_ > 0 ? 1 : .467f); \
            (b).g = w_ > 32 ? 32 * 256 : (int)(w_ * 256); \
        } } while (0)
    for (int y = c.y0; y < c.y1; y++) {
        uint16_t *o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        const uint16_t *flat = src + (y - B.y0) * bw - B.x0;
        int Y = y * 256 + 128 - cy;
        float dy = Y / 256.0f * iy, dy2 = dy * dy * 256, ly = dy * f->ly, room = LENS_N - 1 - dy2;
        memcpy(o + c.x0, flat + c.x0, (size_t)(c.x1 - c.x0) * 2);
        if (room <= 0) continue;
        int half = (int)(sqrtf(room / 256) * L->rx) + 1, x = MAX(c.x0, (int)L->cx - half), end = MIN(c.x1, (int)L->cx + half + 1);
        if (x >= end) continue;
        bend_t a, b;
        BEND(a, x);
        while (x < end) {
            int n = a.i < 110 ? 8 : 4;
            if (x + n < end) {
                BEND(b, x + n);
                if (n == 8 && b.i > 125) { n = 4; BEND(b, x + n); }
            }
            if (x + n < end && a.i < rim_i && b.i < rim_i) {
                int sh = n == 8 ? 3 : 2, u = a.u, v = a.v, g = a.g, du = (b.u - u) >> sh, dv = (b.v - v) >> sh, dg = (b.g - g) >> sh;
                if (g < 512 && b.g < 512) { // no visible glare: just moved pixels
                    if (solid >= 32) for (int e = x + n; x < e; x++, u += du, v += dv) o[x] = src[(v >> 8) * bw + (u >> 8)];
                    else for (int e = x + n; x < e; x++, u += du, v += dv) o[x] = blend(o[x], spread(src[(v >> 8) * bw + (u >> 8)]), (uint32_t)solid);
                } else for (int e = x + n; x < e; x++, u += du, v += dv, g += dg) {
                    uint32_t w = (uint32_t)g >> 8;
                    uint16_t p = pack(spread(src[(v >> 8) * bw + (u >> 8)]) * (32 - w) + MASK2 * w);
                    o[x] = solid >= 32 ? p : blend(o[x], spread(p), (uint32_t)solid);
                }
                a = b;
            } else { // outline: exact and antialiased
                float edge = (1 - sqrtf((a.i + .5f) / 256)) * L->rx + .5f;
                int k = a.i < rim_i ? solid : edge <= 0 ? 0 : edge < 1 ? (int)(edge * solid) : solid;
                if (k) {
                    uint32_t w = (uint32_t)a.g >> 8;
                    int su = clampi(a.u >> 8, 0, bw - 1), sv = clampi(a.v >> 8, 0, bh - 1);
                    uint16_t p = pack(spread(src[sv * bw + su]) * (32 - w) + MASK2 * w);
                    o[x] = k >= 32 ? p : blend(o[x], spread(p), (uint32_t)k);
                }
                if (++x < end) BEND(a, x);
            }
        }
    }
}

int cut_lens(const frame_t *f, rect_t *out, int max)
{
    rect_t B = lens_box(f->lens), c;
    int n = 0;
    out[n++] = B;
    for (int i = 0; i < f->nrects; i++) {
        rect_t r = f->rects[i];
        if (!cut(r, B, &c)) { if (n < max) out[n++] = r; continue; }
        const rect_t part[4] = { { r.x0, r.y0, r.x1, c.y0 }, { r.x0, c.y1, r.x1, r.y1 }, { r.x0, c.y0, c.x0, c.y1 }, { c.x1, c.y0, r.x1, c.y1 } };
        for (int k = 0; k < 4; k++) if (part[k].x1 > part[k].x0 && part[k].y1 > part[k].y0 && n < max) out[n++] = part[k];
    }
    return n;
}

typedef struct { rect_t r; int i; } hide_t; // what panel i covers completely
typedef struct { const scene_t *s; const frame_t *f; const strip_t *d; tint_t *t; hide_t hide[16]; int n; } comp_t;

// Glass writes every pixel itself, except around the outline. So all but the four corner squares hides what is below.
static void add_hidden(comp_t *m, const op_t *o, int i)
{
    int X0 = o->p[0] * 2, Y0 = o->p[1] * 2, X1 = X0 + o->p[2] * 2, Y1 = Y0 + o->p[3] * 2, R = MIN(o->p[4] * 2, MIN(X1 - X0, Y1 - Y0) / 2);
#define UP(q) (((q) + 3) >> 2)
    const rect_t part[2] = { { UP(X0), UP(Y0 + R), X1 >> 2, (Y1 - R) >> 2 }, { UP(X0 + R), UP(Y0), (X1 - R) >> 2, Y1 >> 2 } };
    for (int k = 0; k < 2 && m->n < 16; k++) {
        rect_t r;
        if (cut(part[k], o->b, &r) && cut(r, m->d->r, &r)) m->hide[m->n++] = (hide_t){ r, i };
    }
}

// Draw operation i (or the wallpaper, -1) where nothing above hides it.
static void draw_seen(comp_t *m, const op_t *op, int i, rect_t c, int k)
{
    for (; k < m->n; k++) {
        rect_t h;
        if (m->hide[k].i <= i || !cut(c, m->hide[k].r, &h)) continue;
        if ((h.x1 - h.x0) * (h.y1 - h.y0) < 200) continue; // not worth splitting for
        const rect_t part[4] = { { c.x0, c.y0, c.x1, h.y0 }, { c.x0, h.y1, c.x1, c.y1 }, { c.x0, h.y0, h.x0, h.y1 }, { h.x1, h.y0, c.x1, h.y1 } };
        for (int p = 0; p < 4; p++) if (part[p].x1 > part[p].x0 && part[p].y1 > part[p].y0) draw_seen(m, op, i, part[p], k + 1);
        return;
    }
    if (op) {
        op_t o = *op;
        o.b = c;
        draw_op(m->s, m->f, &o, m->d, m->t);
    } else {
        strip_t w = { m->d->px + (c.y0 - m->d->r.y0) * m->d->stride + c.x0 - m->d->r.x0, m->d->stride, c };
        draw_wall(m->s, &w);
    }
}

void compose(const scene_t *s, const frame_t *f, const strip_t *d, tint_t *t)
{
    comp_t m = { .s = s, .f = f, .d = d, .t = t };
    for (int i = 0; i < f->nops; i++) if (f->ops[i].type == OP_GLASS) add_hidden(&m, &f->ops[i], i);
    uint32_t t0 = CYCLES(), t1;
    draw_seen(&m, 0, -1, d->r, 0);
    t1 = CYCLES(); t->cyc[T_WALL] += t1 - t0; t0 = t1;
    for (int i = 0; i < f->nops; i++) {
        rect_t b;
        if (!cut(f->ops[i].b, d->r, &b)) continue;
        draw_seen(&m, &f->ops[i], i, b, 0);
        t1 = CYCLES(); t->cyc[f->ops[i].type] += t1 - t0; t0 = t1;
    }
}

static bool digit_bake(scene_t *s, const frame_t *f, const op_t *op, void *(*alloc)(size_t))
{
    const asset_t *m = &s->assets[op->asset];
    uint16_t *img = alloc((size_t)m->w * m->h * 2);
    if (!img) return false;
    memset(img, 0, (size_t)m->w * m->h * 2);
    int x = op->p[0] >> 1, y = op->p[1] >> 1;
    strip_t d = { img, m->w, { x, y, x + m->w, y + m->h } };
    op_t o = *op;
    o.alpha = 255;
    // Draw it solid, so the blend at the outline happens once, later, with the real background.
    static uint8_t full[SCR_W];
    asset_t row = { m->w, 1, 0, full, 0, 0 };
    for (int j = 0; j < m->h; j++) {
        for (int i = 0; i < m->w; i++) full[i] = m->a[j * m->w + i] ? 255 : 0;
        row.nx = m->nx + j * m->w;
        row.ny = m->ny + j * m->w;
        o.p[1] = (int16_t)((y + j) * 2);
        rect_t c = { MAX(x, 0), y + j, MIN(x + m->w, SCR_W), y + j + 1 };
        draw_glyph(s, f, &row, &o, &d, c);
    }
    s->digit[s->ndigit].asset = op->asset;
    s->digit[s->ndigit].x = op->p[0];
    s->digit[s->ndigit].y = op->p[1];
    s->digit[s->ndigit++].img = img;
    return true;
}

bool prepare(scene_t *s, const frame_t *f, void *(*alloc)(size_t))
{
    if (!s->nfrost) { s->lx = f->lx; s->ly = f->ly; }
    bool rest = f->lx == s->lx && f->ly == s->ly;
    for (int i = 0; i < f->nops; i++) {
        const op_t *op = &f->ops[i];
        int j = 0;
        if (op->type == OP_GLASS) {
            uint32_t key = frost_key(op);
            while (j < s->nfrost && s->frost[j].key != key) j++;
            if (j == s->nfrost) {
                uint16_t *img = j < MAX_FROST ? alloc(SCR_W * SCR_H * 2) : 0;
                if (!img) return false;
                frost_bake(s, op, img);
                s->frost[j].key = key;
                s->frost[j].img = img;
                s->nfrost++;
            }
            int R = MIN(op->p[4], MIN(op->p[2], op->p[3]) / 2) >> 1; // whole pixels
            for (j = 0; j < s->ncorner && (s->corner[j]->key != key || s->corner[j]->R != R); j++) { }
            if (rest && j == s->ncorner && j < MAX_CORNERS && R > 0 && R <= 57) {
                corner_t *m = corner_bake(s, f, op, R, alloc);
                if (!m) return false;
                s->corner[s->ncorner++] = m;
            }
            // Panels that move straight up and down keep their straight edges, so those are worth storing.
            static struct { uint32_t key; int x, right, seen; } cand[256];
            static int ncand;
            int X[2] = { op->p[0] >> 1, (op->p[0] + op->p[2]) >> 1 };
            if (rest && R >= BEZEL && !((op->p[0] | op->p[2]) & 1)) for (int e = 0; e < 2; e++) {
                for (j = 0; j < ncand && (cand[j].key != key || cand[j].x != X[e] || cand[j].right != e); j++) { }
                if (j == 256) continue;
                if (j == ncand) { cand[ncand].key = key; cand[ncand].x = X[e]; cand[ncand].right = e; cand[ncand++].seen = 0; }
                if (++cand[j].seen != 4 || s->nside == MAX_SIDES) continue;
                uint16_t *img = alloc(BEZEL * SCR_H * 2);
                if (!img) return false;
                memset(img, 0, BEZEL * SCR_H * 2);
                tint_t t = { 0 };
                row_t r = { .s = s, .k = get_look(s, f, op, &t) };
                int x0 = e ? X[e] - BEZEL : X[e];
                for (r.y = 0; r.y < SCR_H; r.y++) {
                    r.o = img + r.y * BEZEL - x0;
                    r.fr = s->blur + r.y * SCR_W;
                    r.wl = s->wall + r.y * SCR_W;
                    side(&r, r.k->e[e], MAX(x0, 0), MIN(x0 + BEZEL, SCR_W), X[e] * 4, e ? 1 : -1);
                }
                s->side[s->nside].key = key; s->side[s->nside].x = X[e]; s->side[s->nside].right = e; s->side[s->nside++].img = img;
            }
        } else if (op->type == OP_GLYPH && rest) {
            while (j < s->ndigit && (s->digit[j].asset != op->asset || s->digit[j].x != op->p[0] || s->digit[j].y != op->p[1])) j++;
            if (j == s->ndigit && j < MAX_DIGITS && !digit_bake(s, f, op, alloc)) return false;
        }
    }
    return true;
}

/* ---- trace file ---- */
static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
bool trace_open(trace_t *t, const void *data, asset_t *A, int max)
{
    const uint8_t *b = data;
    if (memcmp(b, "GLB1", 4)) return false;
    *t = (trace_t){ b, (int)u32(b + 16), (int)u32(b + 12), (int)u32(b + 20), (int)u32(b + 24) };
    if (t->nassets > max) return false;
    for (int i = 0; i < t->nassets; i++) {
        const uint8_t *h = b + 64 + i * 12, *p = b + u32(h + 8);
        asset_t *a = &A[i];
        memset(a, 0, sizeof *a);
        memcpy(&a->w, h, 2);
        memcpy(&a->h, h + 2, 2);
        int n = a->w * a->h, type = (int)u32(h + 4);
        if (type == 3) { a->rgb = (const uint16_t *)p; a->a = p + ((n * 2 + 3) & ~3); }
        else a->a = p;
        if (type == 2) { a->nx = (const int8_t *)p + n; a->ny = a->nx + n; }
    }
    return true;
}
const char *trace_gesture(const trace_t *t, int i, const uint8_t **fr, int *n)
{
    const uint8_t *h = t->base + 64 + t->nassets * 12 + i * 28;
    *fr = t->base + u32(h + 20);
    *n = (int)u32(h + 24);
    return (const char *)h;
}
const uint8_t *trace_next(const uint8_t *p, frame_t *f)
{
    memcpy(&f->nrects, p, 2);
    memcpy(&f->nops, p + 2, 2);
    f->lx = (int8_t)p[5] / 100.0f;
    f->ly = (int8_t)p[6] / 100.0f;
    bool lens = p[4];
    p += 8;
    f->lens = lens ? (const lens_t *)p : 0;
    if (lens) p += sizeof(lens_t);
    f->rects = (const rect_t *)p;
    p += f->nrects * sizeof(rect_t);
    f->ops = (const op_t *)p;
    return p + f->nops * sizeof(op_t);
}
const uint16_t *trace_wall(const trace_t *t, int w) { return (const uint16_t *)(t->base + u32(t->base + 4 + w * 4)); }
