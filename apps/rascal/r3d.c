#include "r3d.h"
#include <string.h>

#define NEAR .5f
#define ZS (32767.f * NEAR * 65536.f) // 1/z as a number up to 32767, with 16 bits after the point
#define SPAN 16
#define BAND 10                       // rows drawn at a time
#define BANDS 45
#define MAX_NODES 9000
#define NONE 0xFFFF
enum { FLAT, TEX, SKIN, GLOW };

typedef uint32_t __attribute__((may_alias)) word_t;
typedef struct { uint8_t type, n; int16_t y0, y1; uint16_t colour; int32_t bias; const void *mat, *more; float f[12], v[]; } rec_t; // f: value at 0, 0, step across, step down, for 1/z and up to three more. v: corners x, y
typedef struct { uint16_t rec, next; } node_t;
struct ctx { uint8_t *pool; node_t *node; uint32_t used, cap; int nnode, count; uint16_t head[2][BANDS], tail[2][BANDS]; float lut[32]; };

cam_t cam;
opt_t opt = { SIZE_LOW, true, true };
uint8_t fog_rgb[3];
static ctx_t ctx[2];
static struct { const uint8_t *img; const uint16_t *pal, *ground; int w, h, ox, oy; } sky;
static const uint8_t *spot;
static APP_SLOW uint16_t work[2][184 * (BAND + 1) * 2] __attribute__((aligned(16))); // depth of a band, and its colours where the launcher's strip has no room for them. Too large for the fast memory: next to Wi-Fi there may be none, and then nothing of the app would be in it
static struct { uint32_t frame; int band; } kept[2];
static uint32_t frame;
static struct { int n; void (*run)(ctx_t *, int); } job;
static struct { uint32_t frame, shapes, all; } spent[2]; // each core has a clock of its own
static volatile int job_next, job_done[2], job_wants[2], job_turn;
static int next_job(int me) // takes turns by Peterson's rule, as the processor's own way to do this does not work in slow memory
{
    job_wants[me] = 1; job_turn = !me;
    __sync_synchronize();
    while (job_wants[!me] && job_turn == !me) {}
    const int i = job_next;
    job_next = i + 1;
    __sync_synchronize();
    job_wants[me] = 0;
    return i;
}
static inline bool jobs_open(void) { return job_done[0] + job_done[1] < job.n; }

float haze(float z) { float f = clampf((z - 12) * (1 / 46.f), 0, 1); return f * (2 - f); }
uint16_t rgb16(float r, float g, float b)
{
    int R = (int)r, G = (int)g, B = (int)b;
    R = R < 0 ? 0 : R > 255 ? 255 : R; G = G < 0 ? 0 : G > 255 ? 255 : G; B = B < 0 ? 0 : B > 255 ? 255 : B;
    return R >> 3 << 11 | G >> 2 << 5 | B >> 3;
}
bool r3d_memory(void *mem, size_t n)
{
    const size_t each = n / 2 & ~63u, nodes = MAX_NODES * sizeof(node_t);
    if (each < nodes + 65536) return false;
    for (int i = 0; i < 2; i++) {
        uint8_t *p = (uint8_t *)mem + i * each;
        ctx[i].node = (node_t *)p;
        ctx[i].pool = p + nodes;
        ctx[i].cap = MIN(each - nodes, 65535u * 4) - 256;
    }
    return true;
}
void r3d_glow_picture(const uint8_t *p) { spot = p; }
void r3d_camera(v3 at, float pitch, float roll)
{
    cam.w = opt.size == SIZE_FULL ? SCR_W : SCR_W / 2;
    cam.h = opt.size == SIZE_LOW ? SCR_H / 2 : SCR_H;
    cam.c = at; cam.sp = fsin(pitch); cam.cp = fcos(pitch); cam.sr = fsin(roll); cam.cr = fcos(roll);
    cam.fx = 386.f * cam.w / SCR_W; cam.fy = 386.f * cam.h / SCR_H;
}
void r3d_sky(const uint8_t *img, const uint16_t *pal, int w, int h, int ox, int oy, const uint16_t *ground)
{
    sky.img = img; sky.pal = pal; sky.w = w; sky.h = h; sky.ox = ox; sky.oy = oy; sky.ground = ground;
}
void r3d_begin(int jobs, void (*run)(ctx_t *, int))
{
    for (int i = 0; i < 2; i++) { ctx[i].used = 0; ctx[i].nnode = ctx[i].count = 0; memset(ctx[i].head, 255, sizeof ctx[i].head); }
    job.n = jobs; job.run = run;
    frame++;
    job_next = job_done[0] = job_done[1] = job_wants[0] = job_wants[1] = 0;
    __sync_synchronize();
}
void r3d_took(float *s, float *p, int *n)
{
    const int c = spent[1].frame == frame && spent[1].all > spent[0].all; // the core that worked longer
    *s = spent[c].shapes / 240000.f; *p = (spent[c].all - spent[c].shapes) / 240000.f; *n = ctx[0].count + ctx[1].count;
}

/* ---------- shapes: turning, cutting, and the slopes that drawing needs ---------- */
APP_HOT static rec_t *shape(ctx_t *g, int type, const v3 *p, const float *at, int na, int n)
{
    float A[8][6], B[10][6], S[10][6];
    const int st = 3 + na;
    int m = 0, in = 0;
    for (int i = 0; i < n; i++) {
        const float x = p[i].x - cam.c.x, y = p[i].y - cam.c.y, z = p[i].z - cam.c.z, v = y * cam.cp + z * cam.sp;
        A[i][0] = x * cam.cr - v * cam.sr; A[i][1] = x * cam.sr + v * cam.cr; A[i][2] = z * cam.cp - y * cam.sp;
        for (int j = 0; j < na; j++) A[i][3 + j] = at[i * na + j];
        in += A[i][2] >= NEAR;
    }
    if (!in) return 0;
    float (*C)[6] = A;
    if (in == n) m = n;
    else {
        for (int i = 0; i < n; i++) {
            const float *a = A[i], *b = A[i + 1 == n ? 0 : i + 1];
            if (a[2] >= NEAR) memcpy(B[m++], a, sizeof B[0]);
            if ((a[2] >= NEAR) != (b[2] >= NEAR)) { const float t = (NEAR - a[2]) * rcp(b[2] - a[2]); for (int j = 0; j < st; j++) B[m][j] = a[j] + (b[j] - a[j]) * t; B[m++][2] = NEAR; }
        }
        if (m < 3) return 0;
        C = B;
    }
    const float hw = cam.w * .5f, hh = cam.h * .5f;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < m; i++) {
        const float q = rcp(C[i][2]), X = hw + cam.fx * C[i][0] * q, Y = hh - cam.fy * C[i][1] * q;
        S[i][0] = X; S[i][1] = Y; S[i][2] = q;
        for (int j = 3; j < st; j++) S[i][j] = type == SKIN ? C[i][j] : C[i][j] * q;
        x0 = MIN(x0, X); x1 = MAX(x1, X); y0 = MIN(y0, Y); y1 = MAX(y1, Y);
    }
    if (x1 < 0 || x0 > cam.w || y1 < 0 || y0 > cam.h) return 0;
    const int t = MAX(0, iceil(y0 - .5f)), e = MIN(cam.h - 1, ifloor(y1 - .5f));
    if (e < t || iceil(x0 - .5f) > ifloor(x1 - .5f)) return 0;
    float best = 0;
    int bi = 1;
    for (int i = 1; i < m - 1; i++) { const float a = fabs1((S[i][0] - S[0][0]) * (S[i + 1][1] - S[0][1]) - (S[i + 1][0] - S[0][0]) * (S[i][1] - S[0][1])); if (a > best) { best = a; bi = i; } }
    if (best < .05f || g->used + sizeof(rec_t) + m * 8 > g->cap) return 0;
    rec_t *r = (rec_t *)(g->pool + g->used);
    const float ax = S[bi][0] - S[0][0], ay = S[bi][1] - S[0][1], bx = S[bi + 1][0] - S[0][0], by = S[bi + 1][1] - S[0][1], det = rcp(ax * by - bx * ay);
    for (int j = 0; j <= na; j++) {
        const float u = S[bi][2 + j] - S[0][2 + j], v = S[bi + 1][2 + j] - S[0][2 + j], gx = (u * by - v * ay) * det, gy = (ax * v - bx * u) * det;
        r->f[j * 3] = S[0][2 + j] + (.5f - S[0][0]) * gx + (.5f - S[0][1]) * gy; r->f[j * 3 + 1] = gx; r->f[j * 3 + 2] = gy;
    }
    r->type = type; r->n = m; r->y0 = t; r->y1 = e;
    for (int i = 0; i < m; i++) { r->v[i * 2] = S[i][0]; r->v[i * 2 + 1] = S[i][1]; }
    const int late = type == GLOW, id = g->used / 4;
    for (int b = MAX(0, t - 1) / BAND; b <= e / BAND && b < BANDS; b++) { // a band also needs the row below it, to smooth the coarse picture
        if (g->nnode == MAX_NODES) return 0;
        const int k = g->nnode++;
        g->node[k] = (node_t){ id, NONE };
        if (g->head[late][b] == NONE) g->head[late][b] = k; else g->node[g->tail[late][b]].next = k;
        g->tail[late][b] = k;
    }
    g->used += (sizeof(rec_t) + m * 8 + 3) & ~3u;
    g->count++;
    return r;
}
void shape_flat(ctx_t *g, const v3 *p, int n, uint16_t c, int bias) { rec_t *r = shape(g, FLAT, p, 0, 0, n); if (r) { r->colour = c; r->bias = bias; } }
void shape_tex(ctx_t *g, const v3 *p, const float *uv, int n, const mat_t *m, int bias)
{
    if (!opt.tex) { // the average colour of the picture
        float z = 0;
        for (int i = 0; i < n; i++) z += p[i].z;
        const int l = MIN(15, (int)(haze(z / n - cam.c.z) * 16));
        shape_flat(g, p, n, m->lut[l << 6 | m->t->lvl[m->t->top][9]], bias);
        return;
    }
    float at[16];
    const float k = 1.f / (1 << m->t->log2);
    for (int i = 0; i < n * 2; i++) at[i] = uv[i] * k;
    rec_t *r = shape(g, TEX, p, at, 2, n);
    if (r) { r->mat = m->t; r->more = m->lut; r->bias = bias; }
}
void shape_skin(ctx_t *g, const v3 *p, const float *uvb, int n, const coat_t *c, const uint16_t *ramps) { rec_t *r = shape(g, SKIN, p, uvb, 3, n); if (r) { r->mat = c; r->more = ramps; r->bias = 0; } }
void shape_glow(ctx_t *g, const v3 *p, const float c[3], int bias)
{
    static const float UV[8] = { 0, 0, 63.9f, 0, 63.9f, 63.9f, 0, 63.9f };
    if (!opt.glow) return;
    rec_t *r = shape(g, GLOW, p, UV, 2, 4);
    if (!r) return;
    const int R = MIN(31, (int)c[0] >> 3), G = MIN(63, (int)c[1] >> 2), B = MIN(31, (int)c[2] >> 3);
    r->mat = (const void *)(uintptr_t)(R << 11 | G << 5 | B); r->bias = bias;
}

/* ---------- pixels ---------- */
typedef struct { uint16_t *px; int stride, x0, x1, y0, y1; uint16_t *z; } tile_t; // px and z are for x 0 and row y0

typedef struct { uint16_t *P, *D; int32_t zz, dz; uint32_t u, du, v, dv; const uint8_t *d; const uint16_t *c; int n, sar; } run_t; // u and v: a whole repeat of the picture is 2^32
#ifdef __XTENSA__
static __attribute__((noinline)) void tex_run(run_t *r) // the innermost loop of the game: 14 instructions a pixel, 6 for a hidden one
{
    #define PIXEL(i, l) "l16ui a13, a4, " #i "\n srai a14, a5, 16\n bge a13, a14, " #l "f\n srl a15, a9\n src a15, a15, a7\n add.n a15, a15, a11\n l8ui a15, a15, 0\n s16i a14, a4, " #i "\n addx2 a15, a15, a12\n l16ui a15, a15, 0\n s16i a15, a3, " #i "\n" #l ": add.n a5, a5, a6\n add.n a7, a7, a8\n add.n a9, a9, a10\n"
    register run_t *a2 __asm__("a2") = r;
    __asm__ volatile(
        "l32i a13, %0, 44\n ssr a13\n l32i a3, %0, 0\n l32i a4, %0, 4\n l32i a5, %0, 8\n l32i a6, %0, 12\n l32i a7, %0, 16\n l32i a8, %0, 20\n l32i a9, %0, 24\n l32i a10, %0, 28\n l32i a11, %0, 32\n l32i a12, %0, 36\n l32i a13, %0, 40\n srli a13, a13, 2\n"
        "loopgtz a13, 8f\n" PIXEL(0, 1) PIXEL(2, 2) PIXEL(4, 3) PIXEL(6, 4) "addi.n a3, a3, 8\n addi.n a4, a4, 8\n 8:\n"
        "l32i a13, %0, 40\n extui a13, a13, 0, 2\n"
        "loopgtz a13, 9f\n" PIXEL(0, 5) "addi.n a3, a3, 2\n addi.n a4, a4, 2\n 9:\n"
        :: "a"(a2) : "a3", "a4", "a5", "a6", "a7", "a8", "a9", "a10", "a11", "a12", "a13", "a14", "a15", "memory");
}
#else
static void tex_run(run_t *r)
{
    for (int i = 0; i < r->n; i++) {
        const int q = r->zz >> 16;
        if (q > r->D[i]) { r->D[i] = q; r->P[i] = r->c[r->d[(r->v >> r->sar) << (32 - r->sar) | r->u >> r->sar]]; }
        r->zz += r->dz; r->u += r->du; r->v += r->dv;
    }
    r->zz -= r->n * r->dz;
}
#endif
static inline uint32_t part(float u) { return (uint32_t)((u - ifloor(u)) * 4294967000.f); } // how far into a repeat
static inline int level(const tex_t *T, float ax, float ay) // which size of the picture, for steps of ax across and ay down
{
    static const float SIZE2[10] = { 0, 0, 0, 64, 256, 1024, 4096, 16384, 65536, 262144 };
    const float m = MAX(ax, ay);
    float rho = (ax * ay + .08f * m * m) * SIZE2[T->log2];
    int lv = 0;
    while (rho > 2.2f && lv < T->top) { lv++; rho *= .25f; }
    return lv;
}
APP_HOT static void tex_rows(const rec_t *r, const tile_t *t, int y0, int rows, const float *lo, const float *hi)
{
    const tex_t *T = r->mat;
    const uint16_t *lut = r->more;
    const float *f = r->f, zx = f[1], zy = f[2], ux = f[4], uy = f[5], vx = f[7], vy = f[8], slope = fabs1(zx);
    run_t s = { .dz = (int32_t)(zx * ZS) };
    int age = 0;
    for (int i = 0; i < rows; i++) {
        if (lo[i] > t->x1 || hi[i] < t->x0) continue;
        const int y = y0 + i, l = MAX(t->x0, iceil(lo[i] - .5f));
        int n = MIN(t->x1, iceil(hi[i] - .5f)) - l;
        if (n <= 0) continue;
        float Q = f[0] + l * zx + y * zy, U = f[3] + l * ux + y * uy, W = f[6] + l * vx + y * vy;
        s.P = t->px + (y - t->y0) * t->stride + l; s.D = t->z + (y - t->y0) * cam.w + l;
        s.zz = (int32_t)(Q * ZS) + (r->bias << 16);
        if (slope * n < .06f * Q) { // about as far away on the left as on the right, as floors and walls ahead are: one piece
            const float h = n * .5f, z = rcp(Q + h * zx), u = (U + h * ux) * z, v = (W + h * vx) * z, du = (ux - u * zx) * z, dv = (vx - v * zx) * z;
            if (!(age++ & 3)) { // for four rows at once
                const int lv = level(T, fabs1(du) + fabs1(dv), (fabs1(uy - u * zy) + fabs1(vy - v * zy)) * z);
                s.sar = 32 - T->log2 + lv; s.d = T->lvl[lv];
                s.c = lut + (z < 12 ? 0 : MIN(15, (int)(haze(z) * 16)) << 6);
            }
            s.n = n;
            s.u = part(u - h * du); s.v = part(v - h * dv); s.du = (uint32_t)(int32_t)(du * 4294967296.f); s.dv = (uint32_t)(int32_t)(dv * 4294967296.f);
            tex_run(&s);
            continue;
        }
        age = 0;
        const int most = slope * 32 < .15f * Q ? 32 : SPAN;
        float z = rcp(Q), u = U * z, v = W * z;
        while (n > 0) {
            const int k = MIN(most, n);
            const float in = k == SPAN ? 1.f / SPAN : rcp(k);
            Q += k * zx; U += k * ux; W += k * vx;
            const float z2 = rcp(Q), u2 = U * z2, v2 = W * z2, du = (u2 - u) * in, dv = (v2 - v) * in;
            const int lv = level(T, fabs1(du) + fabs1(dv), (fabs1(uy - u * zy) + fabs1(vy - v * zy)) * z);
            s.n = k; s.sar = 32 - T->log2 + lv; s.d = T->lvl[lv];
            s.c = lut + (z < 12 ? 0 : MIN(15, (int)(haze(z) * 16)) << 6);
            s.u = part(u); s.v = part(v); s.du = (uint32_t)(int32_t)(du * 4294967296.f); s.dv = (uint32_t)(int32_t)(dv * 4294967296.f);
            tex_run(&s);
            s.P += k; s.D += k; s.zz += k * s.dz;
            n -= k; z = z2; u = u2; v = v2;
        }
    }
}
APP_HOT static void skin_row(const rec_t *r, int y, int l, int n, uint16_t *P, uint16_t *D)
{
    const coat_t *T = r->mat;
    const uint16_t *ramps = r->more;
    const uint8_t *d = T->d;
    const int sh = T->log2, mask = (1 << sh) - 1;
    const float *f = r->f;
    int32_t zz = (int32_t)((f[0] + l * f[1] + y * f[2]) * ZS), a = (int32_t)((f[3] + l * f[4] + y * f[5]) * 65536), b = (int32_t)((f[6] + l * f[7] + y * f[8]) * 65536), c = (int32_t)((f[9] + l * f[10] + y * f[11]) * 65536);
    const int32_t dz = (int32_t)(f[1] * ZS), da = (int32_t)(f[4] * 65536), db = (int32_t)(f[7] * 65536), dc = (int32_t)(f[10] * 65536);
    for (; n; n--) {
        const int q = zz >> 16;
        if (q > *D) {
            *D = q;
            const int t = d[(b >> 16 & mask) << sh | (a >> 16 & mask)];
            int k = (c >> 16) + (t & 15) - 8;
            k = k < 0 ? 0 : k > 63 ? 63 : k;
            *P = ramps[(t >> 4) << 6 | k];
        }
        D++; P++; zz += dz; a += da; b += db; c += dc;
    }
}
APP_HOT static void glow_row(const rec_t *r, int y, int l, int n, uint16_t *P, const uint16_t *D, const uint32_t *lut)
{
    const float *f = r->f, zx = f[1];
    float Q = f[0] + l * zx + y * f[2], U = f[3] + l * f[4] + y * f[5], W = f[6] + l * f[7] + y * f[8], z = rcp(Q), u = U * z, v = W * z;
    int32_t zz = (int32_t)(Q * ZS) + (r->bias << 16);
    const int32_t dz = (int32_t)(zx * ZS);
    while (n > 0) {
        const int k = MIN(SPAN, n);
        const float in = k == SPAN ? 1.f / SPAN : rcp(k);
        Q += k * zx; U += k * f[4]; W += k * f[7];
        const float z2 = rcp(Q), u2 = U * z2, v2 = W * z2;
        int32_t a = (int32_t)(u * 65536), b = (int32_t)(v * 65536);
        const int32_t da = (int32_t)((u2 - u) * in * 65536), db = (int32_t)((v2 - v) * in * 65536);
        for (int i = k; i; i--) {
            const int s = spot[(b >> 10 & 63 << 6) | (a >> 16 & 63)];
            if (s && zz >> 16 > *D) {
                uint32_t o = *P;
                o = ((o | o << 16) & 0x07E0F81F) + lut[s];
                const uint32_t over = o & 0x08010020;
                o |= over - (over >> 5);
                o &= 0x07E0F81F;
                *P = o | o >> 16;
            }
            D++; P++; zz += dz; a += da; b += db;
        }
        n -= k; z = z2; u = u2; v = v2;
    }
}
APP_HOT static void draw_shape(const rec_t *r, const tile_t *t, uint32_t *lut)
{
    const int y0 = MAX(r->y0, t->y0), y1 = MIN(r->y1, t->y1 - 1), rows = y1 - y0 + 1;
    if (rows <= 0) return;
    float lo[BAND + 1], hi[BAND + 1];
    for (int i = 0; i < rows; i++) { lo[i] = 1e9f; hi[i] = -1e9f; }
    for (int i = 0; i < r->n; i++) {
        const float *a = r->v + i * 2, *b = r->v + (i + 1 == r->n ? 0 : i + 1) * 2;
        if (a[1] > b[1]) { const float *q = a; a = b; b = q; }
        const float dy = b[1] - a[1];
        if (dy < 1e-6f || b[1] < y0 || a[1] > y1 + 1) continue;
        const int from = MAX(y0, iceil(a[1] - .5f)), to = MIN(y1, iceil(b[1] - .5f) - 1);
        if (to < from) continue;
        const float s = (b[0] - a[0]) * rcp(dy);
        float x = a[0] + (from + .5f - a[1]) * s;
        for (int y = from - y0; y <= to - y0; y++, x += s) { if (x < lo[y]) lo[y] = x; if (x > hi[y]) hi[y] = x; }
    }
    if (r->type == TEX) { tex_rows(r, t, y0, rows, lo, hi); return; }
    if (r->type == GLOW) { // how much light for each of 32 steps, with the green in the upper half
        const uint32_t c = (uint32_t)(uintptr_t)r->mat, R = c >> 11, G = c >> 5 & 63, B = c & 31;
        for (int i = 0; i < 32; i++) lut[i] = (G * i / 31) << 21 | (R * i / 31) << 11 | B * i / 31;
    }
    for (int i = 0; i < rows; i++) {
        if (lo[i] > t->x1 || hi[i] < t->x0) continue;
        const int y = y0 + i, l = MAX(t->x0, iceil(lo[i] - .5f)), e = MIN(t->x1, iceil(hi[i] - .5f)), n = e - l, row = y - t->y0;
        if (n <= 0) continue;
        uint16_t *P = t->px + row * t->stride + l, *D = t->z + row * cam.w + l;
        switch (r->type) {
        case FLAT: {
            const uint16_t c = r->colour;
            int32_t zz = (int32_t)((r->f[0] + l * r->f[1] + y * r->f[2]) * ZS) + (r->bias << 16);
            const int32_t dz = (int32_t)(r->f[1] * ZS);
            for (int k = n; k; k--, zz += dz, D++, P++) { const int q = zz >> 16; if (q > *D) { *D = q; *P = c; } }
            break;
        }
        case SKIN: skin_row(r, y, l, n, P, D); break;
        default: glow_row(r, y, l, n, P, D, lut);
        }
    }
}
APP_HOT static void draw_sky(const tile_t *t)
{
    const int sx = SCR_W / cam.w, sy = SCR_H / cam.h;
    for (int y = t->y0; y < t->y1; y++) {
        uint16_t *P = t->px + (y - t->y0) * t->stride;
        const uint16_t *D = t->z + (y - t->y0) * cam.w;
        int q = y * sy - sky.oy, x = t->x0;
        if (q < 0) q = -q; // above the picture, the same again upside down
        if (q >= sky.h) { const uint16_t c = sky.ground[MIN(q, SCR_H - 1)]; for (; x < t->x1; x++) if (!D[x]) P[x] = c; continue; }
        const uint8_t *s = sky.img + q * sky.w + sky.ox + x * sx;
        const uint16_t *pal = sky.pal;
        #define SKY(i) if (!D[i]) P[i] = pal[s[(i) * sx]]
        P += x; D += x;
        int n = t->x1 - x;
        for (; n && (uintptr_t)D & 7; n--, P++, D++, s += sx) SKY(0);
        for (; n >= 4; n -= 4, P += 4, D += 4, s += 4 * sx) {
            const uint32_t a = ((const word_t *)D)[0], b = ((const word_t *)D)[1];
            if (!(a | b)) { P[0] = pal[s[0]]; P[1] = pal[s[sx]]; P[2] = pal[s[2 * sx]]; P[3] = pal[s[3 * sx]]; }
            else if (!(a & 0xFFFF) || !(a >> 16) || !(b & 0xFFFF) || !(b >> 16)) { SKY(0); SKY(1); SKY(2); SKY(3); }
        }
        for (; n; n--, P++, D++, s += sx) SKY(0);
    }
}
static void draw_band(int band, const tile_t *t)
{
    uint32_t *lut = (uint32_t *)ctx[app_core()].lut;
    memset(t->z, 0, (t->y1 - t->y0) * cam.w * 2);
    for (int late = 0; late < 2; late++) {
        for (int c = 0; c < 2; c++) for (int k = ctx[c].head[late][band]; k != NONE; k = ctx[c].node[k].next) draw_shape((const rec_t *)(ctx[c].pool + ctx[c].node[k].rec * 4), t, lut);
        if (!late) draw_sky(t);
    }
}
static inline uint16_t half(uint16_t a, uint16_t b) { return (a & b) + (((a ^ b) & 0xF7DE) >> 1); }
APP_HOT static void widen(const uint16_t *a, const uint16_t *b, uint16_t *o, int x0, int x1) // a row at double width; b is the row below, or a
{
    for (int x = x0; x < x1; x++) {
        const int i = x >> 1, j = x & 1 && i < SCR_W / 2 - 1 ? i + 1 : i;
        uint16_t p = i == j ? a[i] : half(a[i], a[j]);
        if (a != b) p = half(p, i == j ? b[i] : half(b[i], b[j]));
        o[x] = p;
    }
}
static inline uint32_t half2(uint32_t a, uint32_t b) { return (a & b) + (((a ^ b) & 0xF7DEF7DE) >> 1); }
APP_HOT static void widen_all(const word_t *a, const word_t *b, word_t *o) // the usual case, a whole row, two pixels in each word
{
    word_t mean[SCR_W / 4];
    if (a != b) { for (int i = 0; i < SCR_W / 4; i++) mean[i] = half2(a[i], b[i]); a = mean; }
    uint32_t w = *a++;
#ifdef __XTENSA__
    uint32_t next, m, t, n = SCR_W / 4 - 1;
    const uint32_t mask = 0xF7DEF7DE;
    __asm__ volatile("ssai 16\n loopgtz %6, 1f\n l32i %1, %4, 0\n addi %4, %4, 4\n src %2, %1, %0\n xor %3, %0, %2\n and %2, %0, %2\n and %3, %3, %7\n srli %3, %3, 1\n add %2, %2, %3\n"
                     "slli %3, %0, 16\n src %3, %2, %3\n s32i %3, %5, 0\n srli %2, %2, 16\n src %2, %2, %0\n s32i %2, %5, 4\n addi %5, %5, 8\n mov %0, %1\n 1:\n"
                     : "+r"(w), "=&r"(next), "=&r"(m), "=&r"(t), "+r"(a), "+r"(o) : "r"(n), "r"(mask) : "memory");
#else
    for (int i = 1; i < SCR_W / 4; i++) {
        const uint32_t next = *a++, m = half2(w, w >> 16 | next << 16);
        *o++ = (w & 0xFFFF) | m << 16; *o++ = w >> 16 | (m & 0xFFFF0000);
        w = next;
    }
#endif
    const uint32_t end = w >> 16, mid = half2(w & 0xFFFF, end);
    o[0] = (w & 0xFFFF) | mid << 16; o[1] = end | end << 16;
}
void r3d_draw(uint16_t *px, int stride, rect_t c)
{
    const int me = app_core();
    const uint32_t t0 = cycles();
    if (spent[me].frame != frame) { spent[me].frame = frame; spent[me].shapes = spent[me].all = 0; }
    if (jobs_open()) { // first the shapes, shared out between the cores
        for (int i; (i = next_job(me)) < job.n;) { job.run(&ctx[me], i); __sync_synchronize(); job_done[me]++; }
        while (jobs_open()) {}
        __sync_synchronize();
        spent[me].shapes = cycles() - t0;
    }
    const int sy = SCR_H / cam.h, tall = BAND * sy;
    for (int b = c.y0 / tall; b * tall < c.y1; b++) {
        const int y0 = MAX(c.y0, b * tall), y1 = MIN(c.y1, (b + 1) * tall), most = MIN(SCR_H, (b + 1) * tall);
        if (opt.size == SIZE_FULL) { const tile_t t = { px + y0 * stride, stride, c.x0, c.x1, y0, y1, work[me] }; draw_band(b, &t); continue; }
        const int from = b * BAND, to = MIN(cam.h, from + BAND + (sy > 1));
        uint16_t *tile = work[me] + 184 * (BAND + 1), last[2][184] __attribute__((aligned(4)));
        // the coarse picture and its depth fit into the place of the fine one, which is in fast memory: depth first, colours last, then widened from the top
        const bool here = c.x0 == 0 && c.x1 == SCR_W && stride == SCR_W && y0 == b * tall && y1 == most && !((uintptr_t)(px + y0 * stride) & 7);
        if (here) { tile = px + y1 * stride - (to - from) * 184; const tile_t t = { tile, 184, 0, 184, from, to, px + y0 * stride }; draw_band(b, &t); }
        else if (kept[me].frame != frame || kept[me].band != b) { const tile_t t = { tile, 184, 0, 184, from, to, work[me] }; draw_band(b, &t); kept[me].frame = frame; kept[me].band = b; }
        for (int y = y0; y < y1; y++) {
            const uint16_t *a = tile + (y / sy - from) * 184, *d = sy > 1 && y & 1 && y / 2 + 1 < to ? a + 184 : a;
            if (here && y == y1 - 1) { const bool two = a != d; memcpy(last[0], a, 368); if (two) memcpy(last[1], d, 368); a = last[0]; d = two ? last[1] : a; } // it would write over itself
            if (c.x0 == 0 && c.x1 == SCR_W && !((uintptr_t)(px + y * stride) & 3)) widen_all((const word_t *)a, (const word_t *)d, (word_t *)(px + y * stride)); else widen(a, d, px + y * stride, c.x0, c.x1);
        }
    }
    spent[me].all += cycles() - t0;
}
