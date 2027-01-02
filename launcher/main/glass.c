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

static void frost_run(const scene_t *s, uint32_t key, uint16_t *out, int from, int n)
{
    int a = key >> 24, q = 255 - a, r = key >> 16 & 255, g = key >> 8 & 255, b = key & 255;
    uint16_t rt[32], gt[64], bt[32];
    for (int i = 0; i < 64; i++) {
        int v = i * 255 / 31, w = i * 255 / 63;
        if (i < 32) rt[i] = (uint16_t)(((v * q + r * a) / 255 * 31 + 127) / 255 << 11);
        if (i < 32) bt[i] = (uint16_t)(((v * q + b * a) / 255 * 31 + 127) / 255);
        gt[i] = (uint16_t)(((w * q + g * a) / 255 * 63 + 127) / 255 << 5);
    }
    for (int i = from; i < from + n; i++) { uint16_t p = s->blur[i]; out[i] = rt[p >> 11] | gt[(p >> 5) & 63] | bt[p & 31]; }
}
void frost_copy(scene_t *s, uint32_t key, int from, int n)
{
    for (int i = 0; i < MAX_FROST; i++) if (s->frost[i].key == key) frost_run(s, key, s->frost[i].img, from, n);
}
void frost_need(scene_t *s, uint32_t key)
{
    int old = 0;
    s->tick++;
    for (int i = 0; i < s->nfrost; i++) {
        if (s->frost[i].key == key) { s->frost[i].used = s->tick; return; }
        if (s->frost[i].key == 0 ? s->frost[old].key != 0 : s->frost[old].key != 0 && s->frost[i].used < s->frost[old].used) old = i;
    }
    frost_run(s, key, s->frost[old].img, 0, SCR_W * SCR_H);
    s->frost[old].key = key;
    s->frost[old].used = s->tick;
    s->epoch++;
}
void *frost_lend(scene_t *s, uint32_t keep)
{
    s->nfrost = 1;
    for (int i = 1; i < MAX_FROST; i++) s->frost[i].key = 0;
    s->epoch++;
    frost_need(s, keep);
    return s->frost[1].img;
}
void frost_return(scene_t *s) { s->nfrost = MAX_FROST; }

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
    for (int i = 0; i < 4; i++) if (t->look[i].key == key && t->look[i].lx == f->lx && t->look[i].ly == f->ly && t->look[i].epoch == s->epoch) return &t->look[i];
    look_t *k = &t->look[t->next];
    t->next = (t->next + 1) & 3;
    k->key = key; k->epoch = s->epoch; k->lx = f->lx; k->ly = f->ly;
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
    if (rest) for (int i = 0; i < MAX_SIDES; i++) if (s->side[i].key == r.k->key && s->side[i].x == (s->side[i].right ? X1 >> 2 : X0 >> 2)) edge[s->side[i].right] = s->side[i].img;
    if (rest && (X0 + R) / 4 + 30 <= SCR_W && (X1 - R) / 4 >= 30)
        for (int i = 0; i < MAX_CORNERS; i++) if (s->corner[i].key == r.k->key && s->corner[i].R == R >> 2) { map = &s->corner[i]; break; }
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
static void corner_bake(const scene_t *s, corner_t *m, uint32_t key, int R)
{
    const op_t glass = { .alpha = key >> 24, .r = key >> 16, .g = key >> 8, .bl = key }, *op = &glass;
    const frame_t frame = { .lx = s->lx, .ly = s->ly }, *f = &frame;
    m->key = 0;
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
    if (total > CORNER_CELLS) return;
    static tint_t t;
    const look_t *k = get_look(s, f, op, &t);
    int lx = (int)(f->lx * 256), ly = (int)(f->ly * 256);
    for (int q = 0; q < 4; q++) {
        cell_t *c = m->cell[q];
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
    m->key = key;
    m->R = R;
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

static void draw_mask_faded(const asset_t *m, const op_t *op, const strip_t *d, rect_t c) // thins out towards the sides, which are p[2] and p[3]. p[4]: over how many pixels, left and right
{
    int X = op->p[0] >> 1, Y = op->p[1] >> 1, al = op->alpha + 1, l = op->p[4] & 255, r = op->p[4] >> 8;
    uint32_t sp = spread(rgb565(op->r, op->g, op->bl));
    for (int x = c.x0; x < c.x1; x++) {
        int a = al, i = x - op->p[2], j = op->p[3] - 1 - x;
        if (i < l) a = a * (2 * i + 1) / (2 * l);
        if (j < r) a = a * (2 * j + 1) / (2 * r);
        const uint8_t *from = m->a + (c.y0 - Y) * m->w + x - X;
        uint16_t *o = d->px + (c.y0 - d->r.y0) * d->stride + x - d->r.x0;
        for (int y = c.y0; y < c.y1; y++, from += m->w, o += d->stride) {
            uint32_t v = (*from * a + 1024) >> 11;
            if (v) *o = blend(*o, sp, v > 32 ? 32 : v);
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

// One-colour picture at any size, bilinear. The outermost source pixels are empty.
HOT static void draw_scaled(const asset_t *m, const op_t *op, const strip_t *d, rect_t c)
{
    int al = op->alpha + 1, k = op->p[2] << 4; // source step per pixel, 16.16
    int u0 = ((c.x0 * 8 + 4 - op->p[0]) * k >> 3) - 32768, v = ((c.y0 * 8 + 4 - op->p[1]) * k >> 3) - 32768;
    uint16_t col = rgb565(op->r, op->g, op->bl);
    uint32_t sp = spread(col), um = (uint32_t)(m->w - 1) << 16, vm = (uint32_t)(m->h - 1) << 16;
    for (int y = c.y0; y < c.y1; y++, v += k) {
        if ((uint32_t)v >= vm) continue;
        uint16_t *o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        const uint8_t *a = m->a + (v >> 16) * m->w, *b = a + m->w;
        int fv = (v >> 8) & 255, u = u0;
        for (int x = c.x0; x < c.x1; x++, u += k) {
            if ((uint32_t)u >= um) continue;
            int i = u >> 16, a0 = a[i], a1 = a[i + 1], b0 = b[i], b1 = b[i + 1];
            if (!(a0 | a1 | b0 | b1)) continue;
            int fu = (u >> 8) & 255, t = (a0 << 8) + (a1 - a0) * fu, e = (b0 << 8) + (b1 - b0) * fu;
            uint32_t w = (uint32_t)((((t << 8) + (e - t) * fv) >> 16) * al + 1024) >> 11;
            o[x] = w >= 32 ? col : blend(o[x], sp, w);
        }
    }
}

// Clock digits: thick glass, lit by precomputed surface normals.
HOT static void draw_glyph(const scene_t *s, const frame_t *f, const asset_t *m, const op_t *op, const strip_t *d, rect_t c)
{
    if (f->lx == s->lx && f->ly == s->ly)
        for (int i = 0; i < MAX_DIGITS; i++) if (s->digit[i].asset == op->asset && s->digit[i].x == op->p[0] && s->digit[i].y == op->p[1]) {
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

// Ring or part of one, clockwise from 12 o'clock, with round ends.
HOT static void draw_arc(const op_t *op, const strip_t *d, rect_t c)
{
    float cx = op->p[0] * .5f, cy = op->p[1] * .5f, R = op->p[2] * .5f, th = op->p[3] * .5f, len = op->p[4] * (6.2831853f / 32767);
    float ex = sinf(len), ey = -cosf(len);
    bool full = op->p[4] == 32767, wide = len > 3.1415926f;
    int a = (op->alpha * 32 + 127) / 255;
    uint32_t sp = spread(rgb565(op->r, op->g, op->bl)), k = sp * a + HALF2;
    float out = R + th + .5f, in = R - th - .5f, sout = R + th - .5f, sin_ = R - th + .5f; // s: fully covered
    for (int y = c.y0; y < c.y1; y++) {
        uint16_t *o = d->px + (y - d->r.y0) * d->stride - d->r.x0;
        float dy = y + .5f - cy, y2 = dy * dy;
        if (y2 >= out * out) continue;
        float xo = sqrtf(out * out - y2), xi = y2 < in * in && in > 0 ? sqrtf(in * in - y2) : 0;
        float so = y2 < sout * sout ? sqrtf(sout * sout - y2) : 0, si = y2 < sin_ * sin_ && sin_ > 0 ? sqrtf(sin_ * sin_ - y2) : 0;
        for (int half = 0; half < 2; half++) {
            int x = half ? (int)(cx + xi) : (int)floorf(cx - xo), end = half ? (int)ceilf(cx + xo) : (int)ceilf(cx - xi);
            // whole pixels between sa and sb need no distance
            int sa = half ? (int)ceilf(cx + si) + (si == 0) : (int)ceilf(cx - so) + 1, sb = half ? (int)floorf(cx + so) - 1 : (int)floorf(cx - si) - (si == 0);
            if (half && xi == 0) x = (int)ceilf(cx); // the left half already did the middle
            x = MAX(x, c.x0);
            end = MIN(end, c.x1);
            if (full && sb - sa >= 8) { // plain ring: blend the middle in one go
                int m0 = MAX(sa, x), m1 = MIN(sb, end);
                if (m1 > m0) mix_run(o + m0, o + m0, 32 - a, 0, 0, k, m1 - m0);
                sa = m0; sb = m1;
            } else if (full) sa = sb = end;
            for (; x < end; x++) {
                if (full && x == sa && sb > sa) { x = sb - 1; continue; }
                float dx = x + .5f - cx, v;
                bool on = full || (wide ? dx >= 0 || ex * dy - ey * dx <= 0 : dx >= 0 && ex * dy - ey * dx <= 0);
                if (on && !full && x >= sa && x < sb) { o[x] = a == 32 ? (uint16_t)(sp | sp >> 16) : pack(spread(o[x]) * (32 - a) + k); continue; }
                if (on) v = th - fabsf(sqrtf(dx * dx + y2) - R);
                else {
                    float ax = dx - ex * R, ay = dy - ey * R, e1 = dx * dx + (dy + R) * (dy + R), e2 = ax * ax + ay * ay, lim = (th + .5f) * (th + .5f);
                    if (e1 >= lim && e2 >= lim) continue;
                    v = th - sqrtf(fminf(e1, e2));
                }
                if (v <= -.5f) continue;
                o[x] = blend(o[x], sp, v >= .5f ? (uint32_t)a : (uint32_t)((v + .5f) * a));
            }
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
    case OP_MASK: (op->p[4] ? draw_mask_faded : draw_mask)(&s->assets[op->asset], op, d, c); break;
    case OP_BLIT: draw_blit(&s->assets[op->asset], op, d, c); break;
    case OP_SPRITE: draw_sprite(&s->assets[op->asset], op, d, c); break;
    case OP_GLYPH: draw_glyph(s, f, &s->assets[op->asset], op, d, c); break;
    case OP_ARC: draw_arc(op, d, c); break;
    case OP_CANVAS: s->canvas(op, d, c); break;
    case OP_SCALED: draw_scaled(&s->assets[op->asset], op, d, c); break;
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
    if (o->type == OP_CANVAS) {
        rect_t r;
        if (!o->p[4] && m->n < 16 && cut(o->b, m->d->r, &r)) m->hide[m->n++] = (hide_t){ r, i };
        return;
    }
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
    for (int i = 0; i < f->nops; i++) {
        const op_t *o = &f->ops[i];
        if (o->type == OP_GLASS || o->type == OP_CANVAS || (o->type == OP_RR && o->alpha == 255 && o->p[2] > 200)) add_hidden(&m, o, i);
    }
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

/* ---- stored pictures ---- */
bool glass_pools(scene_t *s, int digit_px, void *(*alloc)(size_t))
{
    bool ok = true;
    uint16_t *frost = alloc(SCR_W * SCR_H * 2 * MAX_FROST);
    if (!frost) return false;
    for (int i = 0; i < MAX_FROST; i++) s->frost[i].img = frost + SCR_W * SCR_H * i;
    s->nfrost = MAX_FROST;
    for (int i = 0; i < MAX_CORNERS; i++) for (int q = 0; q < 4; q++) ok = (s->corner[i].cell[q] = alloc(CORNER_CELLS * sizeof(cell_t))) && ok;
    for (int i = 0; i < MAX_SIDES; i++) ok = (s->side[i].img = alloc(BEZEL * SCR_H * 2)) && ok;
    for (int i = 0; i < MAX_DIGITS; i++) { ok = (s->digit[i].img = alloc((size_t)digit_px * 2)) && ok; s->digit[i].asset = -1; }
    return ok;
}
void glass_wall_changed(scene_t *s, bool all)
{
    for (int i = 0; i < MAX_SIDES; i++) s->side[i].key = 0;
    for (int i = 0; i < MAX_DIGITS; i++) s->digit[i].asset = -1;
    if (all) for (int i = 0; i < MAX_FROST; i++) s->frost[i].key = 0;
    s->epoch++;
}
void glass_light(scene_t *s, float lx, float ly)
{
    if (s->lx == lx && s->ly == ly) return;
    s->lx = lx; s->ly = ly;
    for (int i = 0; i < MAX_CORNERS; i++) s->corner[i].key = 0;
    glass_wall_changed(s, false);
}
static bool corner_find(scene_t *s, uint32_t key, int R, bool make)
{
    int old = 0;
    s->tick++;
    for (int i = 0; i < MAX_CORNERS; i++) {
        corner_t *m = &s->corner[i], *o = &s->corner[old];
        if (m->key == key && m->R == R) { m->used = s->tick; return true; }
        if (o->key && (!m->key || m->used < o->used)) old = i;
    }
    if (make) { corner_bake(s, &s->corner[old], key, R); s->corner[old].used = s->tick; }
    return false;
}
void corner_need(scene_t *s, uint32_t key, int R) { corner_find(s, key, R, true); }

static bool digit_find(scene_t *s, const frame_t *f, const op_t *op)
{
    int place = -1;
    for (int i = 0; i < MAX_DIGITS; i++) {
        if (s->digit[i].asset == op->asset && s->digit[i].x == op->p[0] && s->digit[i].y == op->p[1]) return true;
        bool wanted = false; // still shown?
        for (int k = 0; k < f->nops; k++) if (f->ops[k].type == OP_GLYPH && f->ops[k].asset == s->digit[i].asset && f->ops[k].p[0] == s->digit[i].x && f->ops[k].p[1] == s->digit[i].y) wanted = true;
        if (!wanted) place = i;
    }
    if (place < 0) return true;
    const asset_t *m = &s->assets[op->asset];
    uint16_t *img = s->digit[place].img;
    s->digit[place].asset = -1;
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
    s->digit[place].x = op->p[0];
    s->digit[place].y = op->p[1];
    s->digit[place].asset = op->asset;
    return false;
}

static bool side_find(scene_t *s, const frame_t *f, const op_t *op, uint32_t key, int X, int right)
{
    int old = 0;
    s->tick++;
    for (int i = 0; i < MAX_SIDES; i++) {
        if (s->side[i].key == key && s->side[i].x == X && s->side[i].right == right) { s->side[i].used = s->tick; return true; }
        if (s->side[old].key && (!s->side[i].key || s->side[i].used < s->side[old].used)) old = i;
    }
    uint16_t *img = s->side[old].img;
    static tint_t t;
    row_t r = { .s = s, .k = get_look(s, f, op, &t) };
    int x0 = right ? X - BEZEL : X;
    for (r.y = 0; r.y < SCR_H; r.y++) {
        r.o = img + r.y * BEZEL - x0;
        r.fr = s->blur + r.y * SCR_W;
        r.wl = s->wall + r.y * SCR_W;
        side(&r, r.k->e[right], MAX(x0, 0), MIN(x0 + BEZEL, SCR_W), X * 4, right ? 1 : -1);
    }
    s->side[old].key = key; s->side[old].used = s->tick; s->side[old].x = X; s->side[old].right = right;
    return false;
}

bool bake_some(scene_t *s, const frame_t *f, bool (*more)(void))
{
    static struct { uint32_t key; int x, seen; } was[2][16]; // glass that keeps its place is worth storing
    static int now;
    int n = 0;
    now ^= 1;
    memset(was[now], 0, sizeof was[now]);
    for (int i = f->nops - 1; i >= 0; i--) { // what is on top first
        const op_t *op = &f->ops[i];
        if (op->type == OP_GLASS) {
            uint32_t key = frost_key(op);
            int R = MIN(op->p[4], MIN(op->p[2], op->p[3]) / 2) >> 1, X[2] = { op->p[0] >> 1, (op->p[0] + op->p[2]) >> 1 };
            if (R > 0 && R <= 57 && !corner_find(s, key, R, true) && !more()) return true;
            if (R < BEZEL || s->moving_wall) continue;
            for (int e = 0; e < 2 && n < 16; e++, n++) {
                int seen = 1;
                for (int k = 0; k < 16; k++) if (was[!now][k].key == key && was[!now][k].x == X[e] * 2 + e) seen = was[!now][k].seen + 1;
                was[now][n].key = key; was[now][n].x = X[e] * 2 + e; was[now][n].seen = MIN(seen, 100);
                if (seen >= 3 && X[e] >= 0 && X[e] <= SCR_W && !side_find(s, f, op, key, X[e], e) && !more()) return true;
            }
        } else if (op->type == OP_GLYPH && !s->moving_wall && !digit_find(s, f, op) && !more()) return true;
    }
    return false;
}
