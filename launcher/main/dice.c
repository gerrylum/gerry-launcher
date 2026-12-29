#include "dice.h"
#include <math.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_cpu.h"
#define CORE() esp_cpu_get_core_id()
#define HOT __attribute__((optimize("O3"))) // from flash through the cache: internal memory is needed for Wi-Fi
#else
#define EXT_RAM_BSS_ATTR
#define DRAM_ATTR
#define CORE() 0
#define HOT
#endif
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define PI 3.14159265f
static bool dice_fast; // coarser colours while they roll
static bool again; // draw everything once more

/* ---------- small maths ---------- */
typedef struct { float x, y, z; } v3;
static inline v3 V(float x, float y, float z) { return (v3){ x, y, z }; }
static inline v3 add(v3 a, v3 b) { return V(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline v3 sub(v3 a, v3 b) { return V(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline v3 mul(v3 a, float k) { return V(a.x * k, a.y * k, a.z * k); }
static inline v3 mad(v3 a, v3 b, float k) { return V(a.x + b.x * k, a.y + b.y * k, a.z + b.z * k); }
static inline float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline v3 cross(v3 a, v3 b) { return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline float inverse(float v) // 1 / v for v above 0, quicker than dividing
{
    union { float f; uint32_t i; } a = { v };
    a.i = 0x7EF311C7u - a.i;
    float r = a.f;
    r *= 2 - v * r; r *= 2 - v * r; r *= 2 - v * r;
    return r;
}
static inline float inv_sqrt(float v) // quick, good to about 1 in 10^6
{
    union { float f; uint32_t i; } u = { v };
    u.i = 0x5F375A86 - (u.i >> 1);
    float h = v * .5f, r = u.f;
    r *= 1.5f - h * r * r; r *= 1.5f - h * r * r; r *= 1.5f - h * r * r;
    return r;
}
static inline float len(v3 a) { float q = dot(a, a); return q > 1e-12f ? q * inv_sqrt(q) : 0; }
static inline v3 norm(v3 a) { float q = dot(a, a); return q > 1e-12f ? mul(a, inv_sqrt(q)) : V(0, 0, 0); }
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static float next(uint32_t *s) // the design's random numbers, so grain and cracks come out the same
{
    *s += 0x6D2B79F5;
    uint32_t t = (*s ^ *s >> 15) * (1 | *s);
    t = (t + (t ^ t >> 7) * (61 | t)) ^ t;
    return (t ^ t >> 14) / 4294967296.f;
}
typedef struct { v3 r[3]; } m3; // rows
static m3 qmat(const float *q)
{
    float w = q[0], x = q[1], y = q[2], z = q[3];
    return (m3){ { V(1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)), V(2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)), V(2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)) } };
}
static inline v3 rot(const m3 *m, v3 p) { return V(dot(m->r[0], p), dot(m->r[1], p), dot(m->r[2], p)); }
static inline v3 unrot(const m3 *m, v3 p) { return add(add(mul(m->r[0], p.x), mul(m->r[1], p.y)), mul(m->r[2], p.z)); }

/* ---------- the shapes ---------- */
#define MAX_PTS 20
#define MAX_FACES 20
#define MAX_VERTS 144
#define MAX_POLYS 208
#define MAX_SAMPLES 50
typedef struct { v3 n, c; int value, k, idx[5]; float uv[5][2], edge[5][2]; } face_t; // edge: texture position on the rounded face, uv: of the full corner
typedef struct { uint8_t n, v[5]; int8_t face; } poly_t;
typedef struct {
    int sides, npts, nfaces, nverts, npolys, nsamples;
    v3 pts[MAX_PTS], core[MAX_PTS], samples[MAX_SAMPLES];
    face_t face[MAX_FACES];
    struct { v3 p, n; } vert[MAX_VERTS];
    poly_t poly[MAX_POLYS];
    float ri, r, reach, inertia;
} solid_t;
EXT_RAM_BSS_ATTR static solid_t S;

static int points(int sides, double (*o)[3])
{
    const double g = (1 + sqrt(5)) / 2;
    int n = 0;
#define P(a, b, c) (o[n][0] = (a), o[n][1] = (b), o[n][2] = (c), n++)
    double k = 1;
    if (sides == 4) { P(1, 1, 1); P(1, -1, -1); P(-1, 1, -1); P(-1, -1, 1); k = 1.02; }
    else if (sides == 6) { for (int i = 0; i < 8; i++) P(i & 4 ? 1 : -1, i & 2 ? 1 : -1, i & 1 ? 1 : -1); }
    else if (sides == 8) { P(1, 0, 0); P(-1, 0, 0); P(0, 1, 0); P(0, -1, 0); P(0, 0, 1); P(0, 0, -1); k = 1.62; }
    else if (sides == 10) {
        double a = 1.62, c = cos(M_PI / 5), h = a * (1 - c) / (1 + c);
        for (int i = 0; i < 10; i++) P(1.45 * cos(i * M_PI / 5), 1.45 * sin(i * M_PI / 5), i % 2 ? h : -h);
        P(0, 0, a); P(0, 0, -a);
    } else if (sides == 12) {
        for (int i = 0; i < 4; i++) { double x = i & 2 ? 1 : -1, y = i & 1 ? 1 : -1; P(x, y, -1); P(x, y, 1); P(0, x / g, y * g); P(x / g, y * g, 0); P(y * g, 0, x / g); }
        k = .86;
    } else {
        for (int i = 0; i < 4; i++) { double x = i & 2 ? 1 : -1, y = i & 1 ? 1 : -1; P(0, x, y * g); P(x, y * g, 0); P(y * g, 0, x); }
        k = .8;
    }
    for (int i = 0; i < n; i++) for (int j = 0; j < 3; j++) o[i][j] *= k;
    return n;
}
static int vertex(int core, v3 n) // corners of neighbouring patches are shared
{
    v3 p = mad(S.core[core], n, S.r);
    for (int i = 0; i < S.nverts; i++) if (dot(sub(S.vert[i].p, p), sub(S.vert[i].p, p)) < 1e-8f) return i;
    S.vert[S.nverts].p = p; S.vert[S.nverts].n = n;
    return S.nverts++;
}
static void patch(int face, int n, const int *v)
{
    poly_t *q = &S.poly[S.npolys++];
    q->n = n; q->face = face;
    v3 a = S.vert[v[0]].p, side = cross(sub(S.vert[v[1]].p, a), sub(S.vert[v[2]].p, a)), out = add(add(S.vert[v[0]].n, S.vert[v[1]].n), S.vert[v[2]].n);
    bool turn = dot(side, out) < 0;
    for (int i = 0; i < n; i++) q->v[i] = v[turn ? n - 1 - i : i];
}
static void make_solid(int sides)
{
    if (S.sides == sides) return;
    static double pt[MAX_PTS][3];
    memset(&S, 0, sizeof S);
    S.sides = sides;
    int np = S.npts = points(sides, pt);
    for (int i = 0; i < np; i++) S.pts[i] = V(pt[i][0], pt[i][1], pt[i][2]);
    float d0 = 0;
    for (int i = 0; i < np; i++) for (int j = i + 1; j < np; j++) for (int k = j + 1; k < np; k++) {
        v3 n = cross(sub(S.pts[j], S.pts[i]), sub(S.pts[k], S.pts[i]));
        if (dot(n, n) < 1e-9f) continue;
        n = norm(n);
        float d = dot(n, S.pts[i]);
        if (d < 0) { n = mul(n, -1); d = -d; }
        bool no = false;
        for (int q = 0; q < np && !no; q++) no = dot(n, S.pts[q]) > d + 1e-3f;
        for (int q = 0; q < S.nfaces && !no; q++) no = dot(S.face[q].n, n) > .9999f;
        if (no) continue;
        face_t *f = &S.face[S.nfaces++];
        f->n = n; d0 = d;
        double c[3] = { 0 }, ang[5], N[3], u[3], w[3], l;
        for (int q = 0; q < np && f->k < 5; q++) if (dot(n, S.pts[q]) > d - 1e-3f) f->idx[f->k++] = q;
        for (int q = 0; q < f->k; q++) for (int e = 0; e < 3; e++) c[e] += pt[f->idx[q]][e] / f->k;
        // exact here, so that the first corner, which says where up is on the face, is the design's
        N[0] = n.x; N[1] = n.y; N[2] = n.z;
        for (int e = 0; e < 3; e++) u[e] = pt[f->idx[0]][e] - c[e];
        l = sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        for (int e = 0; e < 3; e++) u[e] /= l;
        w[0] = N[1] * u[2] - N[2] * u[1]; w[1] = N[2] * u[0] - N[0] * u[2]; w[2] = N[0] * u[1] - N[1] * u[0];
        for (int q = 0; q < f->k; q++) {
            double a = 0, b = 0;
            for (int e = 0; e < 3; e++) { double t = pt[f->idx[q]][e] - c[e]; a += t * w[e]; b += t * u[e]; }
            ang[q] = atan2(a, b);
        }
        for (int a = 1; a < f->k; a++) for (int b = a; b > 0 && ang[b] < ang[b - 1]; b--) { double t = ang[b]; ang[b] = ang[b - 1]; ang[b - 1] = t; int s = f->idx[b]; f->idx[b] = f->idx[b - 1]; f->idx[b - 1] = s; }
        f->c = V(c[0], c[1], c[2]);
    }
    S.ri = d0; S.r = sides == 6 ? .2f : .1f; S.reach = len(S.pts[0]);
    S.inertia = sides == 6 ? .667f : .42f * (S.ri + S.reach) * (S.ri + S.reach) / 4 * 1.15f;
    for (int i = 0; i < np; i++) S.core[i] = mul(S.pts[i], (S.ri - S.r) / S.ri);
    int v = 1;
    for (int i = 0; i < S.nfaces; i++) { // opposite faces add up to one more than the number of sides
        if (S.face[i].value) continue;
        S.face[i].value = v;
        for (int j = 0; j < S.nfaces; j++) if (!S.face[j].value && dot(S.face[j].n, S.face[i].n) < -.999f) { S.face[j].value = S.nfaces + 1 - v; break; }
        v++;
    }
    struct { int a, b, f[2], n; } edge[30];
    int ne = 0, seg = sides == 6 ? 4 : 2, id[5];
    for (int i = 0; i < S.nfaces; i++) {
        face_t *f = &S.face[i];
        v3 up = S.pts[f->idx[0]];
        if (sides == 6) up = mul(add(up, S.pts[f->idx[1]]), .5f);
        if (sides == 10) for (int q = 0; q < f->k; q++) if (f->idx[q] >= 10) up = S.pts[f->idx[q]];
        up = norm(sub(up, f->c));
        v3 side = cross(up, f->n);
        float R = 1;
        if (sides != 6) { R = 0; for (int q = 0; q < f->k; q++) R = MAX(R, len(sub(S.pts[f->idx[q]], f->c))); }
        for (int q = 0; q < f->k; q++) {
            v3 a = sub(S.pts[f->idx[q]], f->c), b = sub(mad(S.core[f->idx[q]], f->n, S.r), f->c);
            f->uv[q][0] = .5f + dot(a, side) / R / 2; f->uv[q][1] = .5f - dot(a, up) / R / 2;
            f->edge[q][0] = .5f + dot(b, side) / R / 2; f->edge[q][1] = .5f - dot(b, up) / R / 2;
            id[q] = vertex(f->idx[q], f->n);
            int A = f->idx[q], B = f->idx[(q + 1) % f->k], a0 = MIN(A, B), b0 = MAX(A, B), e = 0;
            while (e < ne && (edge[e].a != a0 || edge[e].b != b0)) e++;
            if (e == ne) { edge[ne].a = a0; edge[ne].b = b0; edge[ne++].n = 0; }
            edge[e].f[edge[e].n++ & 1] = i;
        }
        patch(i, f->k, id);
        if (S.poly[S.npolys - 1].v[0] != id[0]) for (int q = 0; q < f->k / 2; q++) { // keep texture corners with their vertices
            float t; int z = f->k - 1 - q, s;
            for (int e = 0; e < 2; e++) { t = f->edge[q][e]; f->edge[q][e] = f->edge[z][e]; f->edge[z][e] = t; t = f->uv[q][e]; f->uv[q][e] = f->uv[z][e]; f->uv[z][e] = t; }
            s = f->idx[q]; f->idx[q] = f->idx[z]; f->idx[z] = s;
        }
    }
    for (int e = 0; e < ne; e++) for (int i = 0; i < seg; i++) {
        v3 a = S.face[edge[e].f[0]].n, b = S.face[edge[e].f[1]].n;
        v3 n0 = norm(add(mul(a, 1 - (float)i / seg), mul(b, (float)i / seg))), n1 = norm(add(mul(a, 1 - (float)(i + 1) / seg), mul(b, (float)(i + 1) / seg)));
        const int q[4] = { vertex(edge[e].a, n0), vertex(edge[e].b, n0), vertex(edge[e].b, n1), vertex(edge[e].a, n1) };
        patch(-1, 4, q);
        for (int k = 0; k < 2; k++) {
            int c = k ? edge[e].b : edge[e].a;
            const int t[3] = { vertex(c, norm(S.pts[c])), q[k], q[3 - k] };
            patch(-1, 3, t);
        }
    }
    for (int i = 0; i < np; i++) S.samples[S.nsamples++] = S.core[i];
    for (int e = 0; e < ne; e++) S.samples[S.nsamples++] = mul(add(S.core[edge[e].a], S.core[edge[e].b]), .5f);
}

/* ---------- physics ---------- */
typedef struct { v3 x, v, w; float q[4]; m3 m; bool touching; } die_t;
typedef struct { die_t *A, *B; v3 ra, rb, n, an, bn, jt; float pen, jn, kn, b; } contact_t;
#define MAX_CONTACTS 160
static die_t die[MAX_DICE];
EXT_RAM_BSS_ATTR static contact_t con[MAX_CONTACTS];
EXT_RAM_BSS_ATTR static v3 spot[MAX_DICE][MAX_SAMPLES];
static struct { int sides, count, kicks; float unit, hx, hy, wait, quiet, left; bool settled; } W = { .settled = true };
static uint32_t seed = 12345;
static float rnd01(void) { return next(&seed); }
static float rnd11(void) { return next(&seed) * 2 - 1; }

static void wake(void) { W.quiet = 0; W.settled = false; }
void dice_toss(void)
{
    float a = rnd01() * 6.28f;
    wake();
    W.kicks = 2; W.wait = .13f;
    for (int i = 0; i < W.count; i++) {
        float x = rnd11(), y = rnd11();
        die[i].v = V(cosf(a) * 9 + x * 5, sinf(a) * 9 + y * 5, 15 + rnd01() * 5);
        x = rnd11(); y = rnd11();
        die[i].w = mul(norm(V(x, y, rnd11() * .7f)), 20 + rnd01() * 26);
    }
}
static void push(float ax, float ay, float up)
{
    float f = MIN(1, hypotf(ax, ay) / 30);
    wake();
    for (int i = 0; i < W.count; i++) {
        die_t *d = &die[i];
        d->v.x += ax * .32f; d->v.y += ay * .32f; d->v.z += f * 7 * rnd01() + up;
        d->w.x += -ay * .3f + rnd11() * 13 * f; d->w.y += ax * .3f + rnd11() * 13 * f; d->w.z += rnd11() * 8 * f;
        float l = len(d->v), m = len(d->w);
        if (l > 24) d->v = mul(d->v, 24 / l);
        if (m > 38) d->w = mul(d->w, 38 / m);
    }
}
void dice_shake(float dx, float dy) { push(dx, -dy, 0); }
void dice_let_go(void) { wake(); W.kicks = 2; W.wait = 0; }
bool dice_motion(float gx, float gy, float gz, float dt)
{
    static float charge, still;
    static bool on;
    if (dt <= 0) return on;
    float side = hypotf(gx, gy), mag = side + fabsf(gz) * .5f;
    if (!on) { // needs a firm shake, so picking the board up does nothing
        charge = clampf(charge + (mag > .6f ? mag - .3f : -.6f) * dt, 0, 1);
        if (charge < .07f) return false;
        on = true; still = 0;
    }
    still = mag < .4f ? still + dt : 0;
    if (still > .16f) { on = false; charge = 0; dice_let_go(); return false; }
    float k = 3 * 46 * dt / .32f; // three times the real push: the tray is small
    push(gx * k, -gy * k, MIN(fabsf(gz), 3) * 46 * dt * .6f);
    return true;
}
static int top(const die_t *d, float *flat)
{
    v3 up = unrot(&d->m, V(0, 0, 1));
    int b = 0;
    if (S.sides == 4) {
        for (int i = 1; i < 4; i++) if (dot(S.pts[i], up) > dot(S.pts[b], up)) b = i;
        *flat = dot(norm(S.pts[b]), up);
        return b + 1;
    }
    for (int i = 1; i < S.nfaces; i++) if (dot(S.face[i].n, up) > dot(S.face[b].n, up)) b = i;
    *flat = dot(S.face[b].n, up);
    return S.face[b].value;
}
int dice_total(void)
{
    int t = 0;
    float f;
    if (!W.settled) return -1;
    for (int i = 0; i < W.count; i++) t += top(&die[i], &f);
    if (W.sides == PERCENT) { t = (top(&die[0], &f) - 1) * 10 + top(&die[1], &f) - 1; return t ? t : 100; }
    return t;
}
static inline v3 rel(const contact_t *c)
{
    v3 v = add(c->A->v, cross(c->A->w, c->ra));
    return c->B ? sub(v, add(c->B->v, cross(c->B->w, c->rb))) : v;
}
static int ncon;
static struct { knock_t k[16]; int n; float now, last[MAX_DICE][2], loud[MAX_DICE][2], began; } noise;
static void knock(const die_t *A, bool dice, float speed)
{
    int i = A - die;
    // a die lands on several corners within moments, which is one sound
    if (noise.now - noise.last[i][dice] < .035f && speed < noise.loud[i][dice] * 1.6f) return;
    if (noise.n == 16) return;
    noise.last[i][dice] = noise.now; noise.loud[i][dice] = speed;
    noise.k[noise.n++] = (knock_t){ .speed = speed, .after = noise.now - noise.began, .pitch = clampf(powf(62 / W.unit, .4f), .9f, 1.35f), .dice = dice };
}
int dice_knocks(knock_t *o, int most)
{
    int n = MIN(noise.n, most);
    memcpy(o, noise.k, n * sizeof *o);
    noise.n = 0;
    return n;
}
static void touch(die_t *A, die_t *B, v3 p, v3 n, float pen)
{
    if (ncon == MAX_CONTACTS) return;
    contact_t *c = &con[ncon++];
    float ii = 1 / S.inertia, k;
    c->A = A; c->B = B; c->n = n; c->pen = pen; c->jn = 0; c->jt = V(0, 0, 0);
    c->ra = sub(p, A->x); c->an = cross(c->ra, n);
    k = 1 + ii * dot(c->an, c->an);
    A->touching = true;
    if (B) { c->rb = sub(p, B->x); c->bn = cross(c->rb, n); k += 1 + ii * dot(c->bn, c->bn); B->touching = true; }
    c->kn = 1 / k;
    float vn = dot(rel(c), n);
    c->b = vn < -2 ? -.38f * vn : 0;
    if (vn < -1.3f) knock(A, B, -vn);
}
static inline void hit(contact_t *c, v3 j, float ii)
{
    c->A->v = add(c->A->v, j); c->A->w = mad(c->A->w, cross(c->ra, j), ii);
    if (c->B) { c->B->v = sub(c->B->v, j); c->B->w = mad(c->B->w, cross(c->rb, j), -ii); }
}
static HOT void step(float dt)
{
    const float ii = 1 / S.inertia, r = S.r;
    noise.now += dt;
    if (W.kicks && (W.wait -= dt) < 0) { // a second push in the air keeps every side equally likely
        W.kicks--; W.wait = .13f;
        for (int i = 0; i < W.count; i++) {
            die_t *d = &die[i];
            float a = rnd11(), b = rnd11(), c = rnd11();
            d->v = add(d->v, V(a * 9, b * 9, c * 6));
            a = rnd11(); b = rnd11(); c = rnd11();
            d->w = mul(norm(add(norm(d->w), V(a * 1.5f, b * 1.5f, c))), 16 + rnd01() * 26);
        }
    }
    for (int i = 0; i < W.count; i++) {
        die_t *d = &die[i];
        d->v.z -= 46 * dt; d->touching = false;
        d->m = qmat(d->q);
        for (int k = 0; k < S.nsamples; k++) spot[i][k] = add(d->x, rot(&d->m, S.samples[k]));
    }
    ncon = 0;
    const float near = r + .004f;
    for (int i = 0; i < W.count; i++) {
        die_t *A = &die[i];
        bool wall = fabsf(A->x.x) + S.reach > W.hx - .01f || fabsf(A->x.y) + S.reach > W.hy - .01f || A->x.z + S.reach > 5.2f;
        for (int k = 0; k < S.npts; k++) {
            v3 p = spot[i][k];
            if (p.z < near) touch(A, 0, V(p.x, p.y, p.z - r), V(0, 0, 1), r - p.z);
            if (!wall) continue;
            if (5.2f - p.z < near) touch(A, 0, V(p.x, p.y, p.z + r), V(0, 0, -1), r - 5.2f + p.z);
            if (p.x + W.hx < near) touch(A, 0, V(p.x - r, p.y, p.z), V(1, 0, 0), r - W.hx - p.x);
            if (W.hx - p.x < near) touch(A, 0, V(p.x + r, p.y, p.z), V(-1, 0, 0), r - W.hx + p.x);
            if (p.y + W.hy < near) touch(A, 0, V(p.x, p.y - r, p.z), V(0, 1, 0), r - W.hy - p.y);
            if (W.hy - p.y < near) touch(A, 0, V(p.x, p.y + r, p.z), V(0, -1, 0), r - W.hy + p.y);
        }
        for (int j = 0; j < W.count; j++) {
            die_t *B = &die[j];
            v3 o = sub(A->x, B->x);
            if (i == j || dot(o, o) > 4 * S.reach * S.reach) continue;
            float reach = S.reach + r;
            for (int k = 0; k < S.nsamples; k++) {
                v3 e = sub(spot[i][k], B->x);
                if (dot(e, e) > reach * reach) continue;
                v3 l = unrot(&B->m, e);
                float best = -9;
                int f = 0;
                for (int q = 0; q < S.nfaces; q++) { float s = dot(S.face[q].n, l) - S.ri; if (s > best) { best = s; f = q; if (s > r) break; } }
                if (best > r) continue;
                v3 n = rot(&B->m, S.face[f].n);
                touch(A, B, mad(spot[i][k], n, -r), n, r - best);
            }
        }
    }
    for (int it = 0; it < 10; it++) for (contact_t *c = con; c < con + ncon; c++) {
        v3 u = rel(c);
        float vn = dot(u, c->n), push = c->pen > .006f ? MIN(3, .18f * (c->pen - .006f) / dt) : 0;
        float jn = MAX(0, c->jn + (MAX(c->b, push) - vn) * c->kn);
        if (jn != c->jn) { hit(c, mul(c->n, jn - c->jn), ii); u = rel(c); }
        c->jn = jn;
        v3 t = mad(u, c->n, -dot(u, c->n));
        float s2 = dot(t, t);
        if (s2 < 1e-12f) continue;
        v3 a = cross(c->ra, t);
        float k = s2 + ii * dot(a, a);
        if (c->B) { a = cross(c->rb, t); k += s2 + ii * dot(a, a); }
        v3 want = mad(c->jt, t, -s2 / k); // 1 / mass along the slide, without needing its unit vector
        float cap = (c->B ? .06f : .32f) * jn, m2 = dot(want, want);
        if (m2 > cap * cap) want = mul(want, cap * inv_sqrt(m2));
        hit(c, sub(want, c->jt), ii);
        c->jt = want;
    }
    float energy = 0;
    for (int i = 0; i < W.count; i++) {
        die_t *d = &die[i];
        bool slow = len(d->v) + len(d->w) < 1.2f, round = S.sides > 10;
        d->v = mul(d->v, slow ? .985f : .9996f);
        d->w = mul(d->w, slow ? .985f : .9988f);
        if (d->touching) {
            float l = len(d->w);
            d->w = mul(d->w, MAX(0, 1 - dt / (l > 0 ? l : 1)) * (round ? 1 - 3 * dt : 1));
            if (round) d->v = mul(d->v, 1 - dt);
        }
        d->x = mad(d->x, d->v, dt);
        float *q = d->q, a = q[0], b = q[1], c = q[2], e = q[3], x = d->w.x * dt / 2, y = d->w.y * dt / 2, z = d->w.z * dt / 2;
        q[0] = a - x * b - y * c - z * e; q[1] = b + x * a + y * e - z * c; q[2] = c + y * a + z * b - x * e; q[3] = e + z * a + x * c - y * b;
        float l = inv_sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (int k = 0; k < 4; k++) q[k] *= l;
        energy = MAX(energy, len(d->v) + len(d->w));
    }
    W.quiet = energy < .35f ? W.quiet + dt : 0;
    if (W.quiet > .22f) { // a die that leans on something is flicked again
        bool bad = false;
        for (int i = 0; i < W.count; i++) {
            float flat;
            die[i].m = qmat(die[i].q);
            top(&die[i], &flat);
            if (flat >= .985f) continue;
            float a = rnd11(), b = rnd11();
            die[i].v = V(a * 8, b * 8, 11);
            a = rnd11(); b = rnd11();
            die[i].w = V(a * 8, b * 8, 0);
            bad = true;
        }
        if (bad) W.quiet = 0; else W.settled = true;
    }
}
bool dice_step(float dt)
{
    if (W.settled) return false;
    W.left += MIN(dt, .05f);
    int n = (int)(W.left * 240 + .5f);
    W.left -= n / 240.f;
    dice_fast = true;
    noise.began = noise.now;
    while (n-- && !W.settled) step(1 / 240.f);
    if (W.settled) {
        W.left = 0;
        dice_fast = false; // at rest there is time for the fine picture
    }
    return true; // the last positions still have to be drawn
}
static void put_down(void) // new dice lie flat, each with a random side up
{
    int cols = W.count > 4 ? 3 : 2;
    float dx = MIN(3.f, W.hx * 2 / MIN(cols, W.count)), dy = MIN(3.f, W.hy * 2 / ((W.count + cols - 1) / cols));
    for (int i = 0; i < W.count; i++) {
        die_t *d = &die[i];
        memset(d, 0, sizeof *d);
        d->x = V((i % cols - (MIN(cols, W.count) - 1) / 2.f) * dx, (i / cols - ((W.count + cols - 1) / cols - 1) / 2.f) * dy, S.ri);
        if (W.count == 5 && i > 2) d->x.x += dx / 2;
        v3 n = S.face[MIN(S.nfaces - 1, (int)(rnd01() * S.nfaces))].n, down = V(0, 0, -1), a = cross(n, down); // turn this side down
        float q[4] = { 1 + dot(n, down), a.x, a.y, a.z }, t = rnd01() * PI, c = cosf(t), s = sinf(t);
        if (q[0] < 1e-3f) { q[0] = 0; q[1] = 1; q[2] = q[3] = 0; }
        float l = inv_sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        d->q[0] = (c * q[0] - s * q[3]) * l; d->q[1] = (c * q[1] - s * q[2]) * l; d->q[2] = (c * q[2] + s * q[1]) * l; d->q[3] = (c * q[3] + s * q[0]) * l;
        d->m = qmat(d->q);
    }
    W.settled = true;
}

/* ---------- looks ---------- */
enum { T_NONE, T_CRACKS, T_JELLY, T_FROST, T_NEBULA, T_WOOD };
enum { L_SLAB, L_ROMAN, L_GOTHIC, L_RUNE, L_TECH, L_UNCIAL };
typedef struct { const char *name; uint32_t body, rim, edge, ink; uint8_t letters, tex, glow; float rim_glow, shine, sheen[3]; uint32_t tray; } style_t;
static const style_t THEME[6] = {
    { "Ember", 0x2e2523, 0x4a302a, 0xff7a1f, 0xffb52e, L_GOTHIC, T_CRACKS, 1, 0, .55f, { 1, .45f, .2f }, 0x3a231a },
    { "Casino", 0xc0102b, 0xd11a36, 0xff6b7f, 0xffffff, L_SLAB, T_JELLY, 0, 0, 1.25f, { 1, .55f, .6f }, 0x12553a },
    { "Frost", 0xa9d8f0, 0xd2eefb, 0xffffff, 0x0b4469, L_ROMAN, T_FROST, 0, 0, 1.2f, { .8f, .95f, 1 }, 0x234a68 },
    { "Arcane", 0x30146a, 0xd9ab35, 0xe0b63a, 0xffe07a, L_RUNE, T_NEBULA, 0, 0, 1, { .8f, .6f, 1 }, 0x2c1b4d },
    { "Neon", 0x0b0d16, 0x19e3ff, 0x0fa8c4, 0xff4fc3, L_TECH, T_NONE, 1, .92f, .7f, { .3f, .8f, 1 }, 0x141a2e },
    { "Forest", 0x8a5528, 0x9c6433, 0xb9793f, 0xe2f5ac, L_UNCIAL, T_WOOD, 0, 0, .35f, { 1, .8f, .5f }, 0x27402a },
};
static const uint32_t BODY[DICE_BODIES] = { 0x1f6fd6, 0xf2f2f2, 0xf07fb0, 0x1c1c22, 0x1f8f5f, 0xf5c21b }, INKS[DICE_INKS] = { 0xffffff, 0xffd84a, 0x111114, 0xff5a4f, 0x5be3ff };
const char *dice_theme(int i) { return i < 6 ? THEME[i].name : "Mine"; }
uint32_t dice_body(int i) { return BODY[i]; }
uint32_t dice_ink(int i) { return INKS[i]; }
static style_t style(const dice_set_t *s)
{
    if (s->theme < 6) return THEME[s->theme];
    uint32_t b = BODY[s->body];
    return (style_t){ "Mine", b, b, b, INKS[s->ink], s->letters, T_NONE, 0, 0, 1, { 1, 1, 1 }, 0x2a2a33 };
}

/* ---------- pictures of the sides ---------- */
typedef struct { int w, h; float cy, s, wide; const uint8_t *px; } num_t;
static float eight[DICE_LETTERS]; // height of an 8
#define NUMS 29 // 1 to 20, then 0, 00, 30, 40 to 90
static num_t num[DICE_LETTERS][NUMS];
#define WORK_N 224
static uint8_t *pool;    // for each side: colours, colours at half size, glow, glow at half size
static uint32_t *work;   // one side while it is made, 0x00RRGGBB
static uint8_t *plane, *plane2;
static uint16_t *tray_px;
static struct { style_t st; int sides, N; uint32_t made; } tex;
void dice_pool(void *mem) { if (mem != pool) { tex.made = 0; again = true; } pool = mem; }
// The percentile dice have 20 different sides, so they do without the half-size pictures, which only small dice need.
static int tex_size(void) { return tex.N * tex.N * (tex.sides == PERCENT ? 12 : 15) / 4; }
static uint16_t *tex_px(int f, int half) { return (uint16_t *)(pool + f * tex_size()) + (half ? tex.N * tex.N : 0); }
static uint8_t *tex_em(int f, int half) { return pool + f * tex_size() + (tex.sides == PERCENT ? tex.N * tex.N * 2 : tex.N * tex.N * 5 / 2) + (half ? tex.N * tex.N : 0); }

static inline uint32_t over(uint32_t d, uint32_t c, uint32_t a) // a: 0 to 256
{
    uint32_t rb = d & 0xFF00FF, g = d & 0xFF00;
    rb = ((rb << 8) + ((c & 0xFF00FF) - rb) * a) >> 8 & 0xFF00FF;
    g = ((g << 8) + ((c & 0xFF00) - g) * a) >> 8 & 0xFF00;
    return rb | g;
}
#define GRID 57 // soft clouds are worked out on a coarse grid
EXT_RAM_BSS_ATTR static float cloud[GRID][GRID][3];
static void puff(uint32_t col, float al, int n, float size, uint32_t *r)
{
    for (int i = 0; i < n; i++) {
        float x = next(r) * 100, y = next(r) * 100, q = size * (.4f + next(r)), k = 100.f / (GRID - 1), iq = 1 / q;
        int x0 = MAX(0, (int)((x - q) / k)), x1 = MIN(GRID - 1, (int)((x + q) / k) + 1), y0 = MAX(0, (int)((y - q) / k)), y1 = MIN(GRID - 1, (int)((y + q) / k) + 1);
        const float c[3] = { col >> 16, col >> 8 & 255, col & 255 };
        for (int b = y0; b <= y1; b++) for (int a = x0; a <= x1; a++) {
            float dx = a * k - x, dy = b * k - y, t = 1 - sqrtf(dx * dx + dy * dy) * iq;
            if (t > 0) for (int e = 0; e < 3; e++) cloud[b][a][e] += (c[e] * t - cloud[b][a][e]) * al * t;
        }
    }
}
static void fill_clouds(int N)
{
    float k = (GRID - 1.f) / N;
    for (int y = 0; y < N; y++) {
        float gy = (y + .5f) * k;
        int j = MIN(GRID - 2, (int)gy);
        float fy = gy - j;
        for (int i = 0, x = 0; i < GRID - 1; i++) {
            float a[3], d[3], gx = (x + .5f) * k - i;
            for (int e = 0; e < 3; e++) {
                float l = cloud[j][i][e] + (cloud[j + 1][i][e] - cloud[j][i][e]) * fy, m = cloud[j][i + 1][e] + (cloud[j + 1][i + 1][e] - cloud[j][i + 1][e]) * fy;
                a[e] = l + (m - l) * gx; d[e] = (m - l) * k;
            }
            int R = a[0] * 65536, G = a[1] * 65536, B = a[2] * 65536, dr = d[0] * 65536, dg = d[1] * 65536, db = d[2] * 65536;
            for (; x < N && (x + .5f) * k < i + 1; x++, R += dr, G += dg, B += db) work[y * N + x] = (R & 0xFF0000) | (G >> 8 & 0xFF00) | (B >> 16 & 255);
        }
    }
}
static void specks(int N, uint32_t col, float al, int n, float size, uint32_t *r)
{
    float k = N / 100.f;
    for (int i = 0; i < n; i++) {
        float x = next(r) * 100 * k - .5f, y = next(r) * 100 * k - .5f, q = size * (.3f + next(r)) * k, a = al * 256 * MIN(1, 2 * q);
        for (int b = MAX(0, (int)(y - q)); b <= MIN(N - 1, (int)(y + q) + 1); b++) for (int c = MAX(0, (int)(x - q)); c <= MIN(N - 1, (int)(x + q) + 1); c++) {
            float d = clampf(q + .5f - hypotf(c - x, b - y), 0, 1);
            if (d > 0) work[b * N + c] = over(work[b * N + c], col, d * a);
        }
    }
}
static void line(uint8_t *o, int N, float x0, float y0, float x1, float y1, float w) // all in hundredths of the side
{
    float k = N / 100.f, h = w * k / 2, thin = 255 * MIN(1, 2 * h);
    x0 = x0 * k - .5f; x1 = x1 * k - .5f; y0 = y0 * k - .5f; y1 = y1 * k - .5f;
    h = MAX(h, .5f);
    float dx = x1 - x0, dy = y1 - y0, l = 1 / (dx * dx + dy * dy + 1e-6f), e = h + 1;
    int a0 = MAX(0, (int)(MIN(x0, x1) - e)), a1 = MIN(N - 1, (int)(MAX(x0, x1) + e)), b0 = MAX(0, (int)(MIN(y0, y1) - e)), b1 = MIN(N - 1, (int)(MAX(y0, y1) + e));
    for (int b = b0; b <= b1; b++) for (int a = a0; a <= a1; a++) {
        float t = clampf(((a - x0) * dx + (b - y0) * dy) * l, 0, 1), ex = a - x0 - t * dx, ey = b - y0 - t * dy, q = ex * ex + ey * ey;
        if (q > (h + .5f) * (h + .5f)) continue;
        float c = clampf(h + .5f - sqrtf(q), 0, 1) * thin;
        if (c > o[b * N + a]) o[b * N + a] = c;
    }
}
static void crack(uint8_t *o, int N, int seed, float w)
{
    uint32_t r = seed * 77 + 5;
    memset(o, 0, N * N);
    for (int i = 0; i < 5; i++) {
        float a = next(&r) * 6.28f, x = 50 + cosf(a) * 52, y = 50 + sinf(a) * 52;
        a += PI;
        for (int j = 0; j < 4; j++) {
            float b = a + (next(&r) - .5f) * 1.7f, l = 6 + next(&r) * 8, X = x + cosf(b) * l, Y = y + sinf(b) * l;
            line(o, N, x, y, X, Y, w);
            x = X; y = Y;
        }
    }
}
static void paint(int N, const uint8_t *m, uint32_t col, int al) { for (int i = 0; i < N * N; i++) if (m[i]) work[i] = over(work[i], col, m[i] * al >> 8); }
static void grain(const style_t *L, int N, int seed)
{
    uint32_t r = seed + 3;
    for (int j = 0; j < GRID; j++) for (int i = 0; i < GRID; i++) { cloud[j][i][0] = L->body >> 16; cloud[j][i][1] = L->body >> 8 & 255; cloud[j][i][2] = L->body & 255; }
    if (L->tex == T_CRACKS) puff(0x6E5046, .35f, 9, 26, &r);
    if (L->tex == T_FROST) { puff(0xFFFFFF, .7f, 7, 30, &r); puff(0x4696CD, .4f, 6, 26, &r); }
    if (L->tex == T_NEBULA) { puff(0x8C46DC, .6f, 7, 32, &r); puff(0x285ADC, .5f, 6, 28, &r); puff(0xDC46AA, .28f, 4, 24, &r); }
    if (L->tex == T_JELLY) { puff(0xFF5A6E, .35f, 5, 34, &r); puff(0x6E0014, .35f, 5, 30, &r); }
    fill_clouds(N);
    if (L->tex == T_CRACKS) {
        specks(N, 0, .35f, 60, 1.1f, &r);
        crack(plane, N, seed, 5); paint(N, plane, 0xFF5A0A, 72);
        crack(plane, N, seed, 1.7f); paint(N, plane, L->edge, 257);
    }
    if (L->tex == T_NEBULA) specks(N, 0xFFFFFF, .85f, 34, .55f, &r);
    if (L->tex == T_FROST) for (int i = 0; i < 9; i++) {
        float x = next(&r) * 100, y = next(&r) * 100, a = next(&r) * 6.28f;
        memset(plane, 0, N * N);
        line(plane, N, x, y, x + cosf(a) * 34, y + sinf(a) * 34, .7f);
        paint(N, plane, 0xFFFFFF, 192);
    }
    if (L->tex == T_WOOD) for (int i = -4; i < 34; i++) {
        uint32_t c = i % 3 ? 0x3E200A : 0xE2A462;
        float k = N / 100.f, w = (.6f + next(&r) * 1.5f) * k, h = MAX(w / 2, .5f), al = (i % 3 ? .34f : .28f) * 256 * MIN(1, w), y0 = 0, y1 = 0;
        int knot = -100;
        for (int x = 0; x < N; x++) {
            float X = (x + .5f) / k + 4;
            int n = (int)(X / 6);
            if (n != knot) {
                knot = n;
                for (int e = 0; e < 2; e++) { float g = (n + e) * 6 - 4, v = i * 3.3f + 5 * sinf(g * .045f + seed) + 1.6f * sinf(g * .13f + i * .4f); if (e) y1 = v; else y0 = v; }
            }
            float y = (y0 + (y1 - y0) * (X / 6 - n)) * k - .5f, s = (y1 - y0) / 6, c1 = 1 / sqrtf(1 + s * s);
            for (int b = MAX(0, (int)(y - h - 1)); b <= MIN(N - 1, (int)(y + h + 2)); b++) {
                float d = clampf(h + .5f - fabsf(b - y) * c1, 0, 1);
                if (d > 0) work[b * N + x] = over(work[b * N + x], c, d * al);
            }
        }
    }
}
static void word(uint8_t *o, int N, int letters, int n, float x, float y, float high, float wide, float a)
{
    const num_t *m = &num[letters][n - 1];
    float k = MIN(high / eight[letters], wide / m->wide), z = m->s / k, px = 100.f / N, ca = cosf(a) * z, sa = sinf(a) * z, R = hypotf(m->w, m->h) * .5f / z + fabsf(m->cy - m->h * .5f) / z;
    int sub = MAX(1, (int)ceilf(px * z - .15f)), x0 = MAX(0, (int)((x - R) / px)), x1 = MIN(N - 1, (int)((x + R) / px) + 1), y0 = MAX(0, (int)((y - R) / px)), y1 = MIN(N - 1, (int)((y + R) / px) + 1);
    for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
        int sum = 0;
        for (int q = 0; q < sub * sub; q++) {
            float dx = (i + (q % sub + .5f) / sub) * px - x, dy = (j + (q / sub + .5f) / sub) * px - y;
            int u = (int)((dx * ca + dy * sa + m->w * .5f - .5f) * 256 + 65536) - 65536, v = (int)((dy * ca - dx * sa + m->cy - .5f) * 256 + 65536) - 65536, U = u >> 8, V = v >> 8;
            if (U < 0 || V < 0 || U >= m->w - 1 || V >= m->h - 1) continue;
            const uint8_t *s = m->px + V * m->w + U;
            u &= 255; v &= 255;
            sum += (s[0] * (256 - u) + s[1] * u) * (256 - v) + (s[m->w] * (256 - u) + s[m->w + 1] * u) * v;
        }
        sum = (sum >> 16) / (sub * sub);
        if (sum > o[j * N + i]) o[j * N + i] = sum;
    }
}
static int moved(const uint8_t *m, int N, int x, int y, float ox, float oy) // the lettering, shifted
{
    float X = x - ox, Y = y - oy;
    int U = (int)(X + 8) - 8, V = (int)(Y + 8) - 8, u = (X - U) * 16, v = (Y - V) * 16;
    if (U < 0 || V < 0 || U >= N - 1 || V >= N - 1) return 0;
    const uint8_t *s = m + V * N + U;
    return ((s[0] * (16 - u) + s[1] * u) * (16 - v) + (s[N] * (16 - u) + s[N + 1] * u) * v) >> 8;
}
static const uint8_t BAYER[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
static inline uint16_t to565(int r, int g, int b, int d) // 8 bits a channel, d: 0 to 15
{
    r += d >> 1; g += d >> 2; b += d >> 1;
    return MIN(r, 255) >> 3 << 11 | MIN(g, 255) >> 2 << 5 | MIN(b, 255) >> 3;
}
static void make_face(int fi)
{
    static const struct { uint8_t n, y, high, wide; } Z[6] = { { 4, 0, 0, 0 }, { 6, 50, 48, 58 }, { 8, 52, 30, 34 }, { 10, 52, 25, 32 }, { 12, 50, 36, 48 }, { 20, 52, 25, 33 } };
    const style_t *L = &tex.st;
    const face_t *f = &S.face[fi % S.nfaces];
    const int N = tex.N;
    const bool whole = tex.sides == PERCENT;
    int value = f->value;
    if (whole) { value--; value = fi >= 10 ? value ? value : 21 : value == 0 ? 22 : value < 3 ? value * 10 : 20 + value; }
    grain(L, N, fi + S.sides * 31);
    uint8_t *ink = plane2;
    memset(ink, 0, N * N);
    if (S.sides == 4) for (int i = 0; i < 3; i++) { float x = f->uv[i][0] - .5f, y = f->uv[i][1] - .5f; word(ink, N, L->letters, f->idx[i] + 1, 50 + x * 46, 50 + y * 46, 17, 17, atan2f(y, x) + PI / 2); }
    else for (int i = 1; i < 6; i++) if (Z[i].n == S.sides) word(ink, N, L->letters, value, 50, Z[i].y, Z[i].high, Z[i].wide, 0);
    float k = N / 100.f;
    for (int y = 0; y < N; y++) {
        int any = 0;
        for (int x = 0; x < N; x += 2) any |= ink[y * N + x] | ink[MAX(0, y - 3) * N + x] | ink[MIN(N - 1, y + 3) * N + x];
        if (any) for (int x = 0; x < N; x++) { // carved: dark above, light below, then the ink
            uint32_t *p = &work[y * N + x];
            int a = moved(ink, N, x, y, -.9f * k, -1.1f * k), b = moved(ink, N, x, y, .8f * k, k), c = ink[y * N + x];
            if (a) *p = over(*p, 0, a >> 1);
            if (b) *p = over(*p, 0xFFFFFF, b * 72 >> 8);
            if (c) *p = over(*p, L->ink, c + (c >> 7));
        }
    }
    // The rounded rim's colour runs a little way onto the side, which makes the line between them smooth.
    const int rg = L->rim_glow * 255;
    float ea[5], eb[5], ec[5];
    for (int i = 0; i < f->k; i++) {
        const float *a = f->edge[i], *b = f->edge[(i + 1) % f->k];
        float dx = b[0] - a[0], dy = b[1] - a[1], l = 1 / sqrtf(dx * dx + dy * dy);
        if ((.5f - a[0]) * -dy + (.5f - a[1]) * dx < 0) l = -l;
        ea[i] = -dy * l; eb[i] = dx * l; ec[i] = ((.5f / N - a[0]) * -dy + (.5f / N - a[1]) * dx) * l * N;
    }
    for (int y = 0; y < N; y++) for (int side = 0; side < 2; side++) for (int i = 0; i < N; i++) {
        int x = side ? N - 1 - i : i;
        float d = 9;
        for (int e = 0; e < f->k; e++) d = MIN(d, ea[e] * x + eb[e] * y + ec[e]);
        if (d >= 1.4f) break; // inside from here to the other edge
        int k = d <= 0 ? 256 : 256 - (int)(d * 182);
        uint8_t *e = &ink[y * N + x];
        work[y * N + x] = over(work[y * N + x], L->rim, k);
        *e = *e + ((rg - *e) * k >> 8);
        if (L->tex == T_CRACKS) { e = &plane[y * N + x]; *e = *e * (256 - k) >> 8; }
        if (side && i + 1 == N) break;
    }
    uint16_t *o = tex_px(fi, 0), *h = tex_px(fi, 1);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) { uint32_t c = work[y * N + x]; o[y * N + x] = to565(c >> 16, c >> 8 & 255, c & 255, BAYER[y & 3][x & 3]); }
    for (int y = 0; y < N && !whole; y += 2) for (int x = 0; x < N; x += 2) {
        const uint32_t *p = &work[y * N + x];
        uint32_t rb = (p[0] & 0xFF00FF) + (p[1] & 0xFF00FF) + (p[N] & 0xFF00FF) + (p[N + 1] & 0xFF00FF), g = (p[0] >> 8 & 255) + (p[1] >> 8 & 255) + (p[N] >> 8 & 255) + (p[N + 1] >> 8 & 255);
        h[y / 2 * (N / 2) + x / 2] = to565(rb >> 18 & 255, g >> 2, rb >> 2 & 255, BAYER[y / 2 & 3][x / 2 & 3]);
    }
    if (L->glow) {
        uint8_t *e = tex_em(fi, 0), *e2 = tex_em(fi, 1);
        if (L->tex == T_CRACKS) for (int i = 0; i < N * N; i++) { int a = plane[i] * 222 >> 8; e[i] = a + ((255 - a) * ink[i] >> 8); }
        else memcpy(e, ink, N * N);
        for (int y = 0; y < N && !whole; y += 2) for (int x = 0; x < N; x += 2) { const uint8_t *p = e + y * N + x; e2[y / 2 * (N / 2) + x / 2] = (p[0] + p[1] + p[N] + p[N + 1]) >> 2; }
    }
    tex.made |= 1u << fi;
}

/* ---------- light ---------- */
// What a surface looks like by where it faces: brightness (256 is the plain colour) and light added on top.
#define LIT 96
typedef struct { uint16_t l, r, g, b; } lit_t; // r and b in 1/32 of a 5-bit step, g of a 6-bit step
static lit_t *lit;
static uint16_t *rim_lit; // the colour of the rim for each direction
static struct { v3 eye, f, u; float F, cx, cy; } view;
static struct { float shine, sheen[3], tilt, glow; uint32_t rim; } lit_for;
static void make_light(const style_t *L, float tilt)
{
    if (lit_for.shine == L->shine && lit_for.tilt == tilt && lit_for.glow == L->rim_glow && lit_for.rim == L->rim && !memcmp(lit_for.sheen, L->sheen, sizeof L->sheen)) return;
    lit_for.shine = L->shine; lit_for.tilt = tilt; lit_for.glow = L->rim_glow; lit_for.rim = L->rim; memcpy(lit_for.sheen, L->sheen, sizeof L->sheen);
    v3 e = mul(view.f, -1), sun = norm(V(-.5f, .42f, .95f)), fill = norm(V(.8f, -.5f, .35f));
    for (int j = 0; j < LIT; j++) for (int i = 0; i < LIT; i++) {
        float a = (i - (LIT - 1) / 2.f) / (LIT / 2.f - 1), b = (j - (LIT - 1) / 2.f) / (LIT / 2.f - 1), q = a * a + b * b;
        if (q > .9999f) { float k = .9999f * inv_sqrt(q); a *= k; b *= k; q = a * a + b * b; }
        float c = sqrtf(1 - q);
        v3 n = V(a, view.u.y * b + e.y * c, view.u.z * b + e.z * c), r = sub(mul(n, 2 * c), e);
        float sp = MAX(0, dot(r, sun)), sp2 = sp * sp, sp8 = sp2 * sp2 * sp2 * sp2, sp40 = sp8 * sp8 * sp8 * sp8 * sp8;
        float hi = L->shine * (sp8 * 34 + sp40 * 170), fr = (1 - c) * (1 - c) * (1 - c) * 90 * L->shine;
        float lum = .32f + .76f * MAX(0, dot(n, sun)) + .2f * MAX(0, dot(n, fill));
        lit_t *o = &lit[j * LIT + i];
        o->l = lum * 256;
        float k = lum * (1 - L->rim_glow) + 1.12f * L->rim_glow;
        rim_lit[j * LIT + i] = to565(MIN(255, (L->rim >> 16) * k + hi + fr * L->sheen[0]), MIN(255, (L->rim >> 8 & 255) * k + hi + fr * L->sheen[1]), MIN(255, (L->rim & 255) * k + hi + fr * L->sheen[2]), BAYER[j & 3][i & 3]);
        o->r = MIN(255, hi + fr * L->sheen[0]) * (992 / 255.f); o->g = MIN(255, hi + fr * L->sheen[1]) * (2016 / 255.f); o->b = MIN(255, hi + fr * L->sheen[2]) * (992 / 255.f);
    }
}
static void look_from(float tilt, float F, float cx, float cy)
{
    view.f = V(0, sinf(tilt), -cosf(tilt)); view.u = V(0, cosf(tilt), sinf(tilt));
    view.eye = V(0, -15 * sinf(tilt), 15 * cosf(tilt) + .6f);
    view.F = F; view.cx = cx; view.cy = cy;
}
static inline float see(v3 p, float *x, float *y) // returns 1 / depth
{
    v3 e = sub(p, view.eye);
    float iz = inverse(dot(e, view.f)), k = view.F * iz;
    *x = view.cx + k * e.x; *y = view.cy - k * dot(e, view.u);
    return iz;
}

/* ---------- one frame: what the drawing cores need ---------- */
typedef struct { float a, dx, dy; } plane_t; // a at pixel 0, 0
typedef struct { int16_t y0, y1; int8_t n, face; int16_t x[5], y[5]; plane_t p[5]; } shape_t; // corners in 1/16 px. Planes: light x, light y, 1/z, u/z, v/z
#define MAX_HULL 40
#define MAX_SHAPES 110
typedef struct { rect_t box, area; int nhull, nshapes; struct { float a, b, c, inv; } hull[MAX_HULL]; shape_t shape[MAX_SHAPES]; } model_t;
EXT_RAM_BSS_ATTR static model_t model[MAX_DICE];
#define CELL 8
#define GW (SCR_W / CELL + 1)
#define GH (TRAY_H / CELL + 2)
#define PLAIN 16384 // m where nothing changes the tray
typedef struct { int16_t m, r, g, b; } shade_t; // colour = tray * m + rgb. While adding up, m is in 1/8192 and rgb in 1/64 steps, then all grow to what tray_cell wants
EXT_RAM_BSS_ATTR static shade_t shade[GH][GW];
EXT_RAM_BSS_ATTR static uint8_t hidden[GH][GW]; // bit i: under die i
static struct {
    bool tray, all, fast; int n, half, order[MAX_DICE], size;
    rect_t last[MAX_DICE], area[MAX_DICE]; int nlast; float at[MAX_DICE][7];
    int big[3]; // big: the brightest tray colour, in 1/64 steps
} fr;

static void make_tray(uint32_t c)
{
    uint32_t r = 7;
    int R = c >> 16, G = c >> 8 & 255, B = c & 255, most = 0;
    for (int y = 0; y < TRAY_H; y++) {
        float dy = ((float)y / TRAY_H - .36f) * 1.5f;
        for (int x = 0; x < SCR_W; x++) {
            float dx = ((float)x / SCR_W - .42f) * 1.5f, g = MAX(.12f, 1.2f - (dx * dx + dy * dy) * 1.5f) + (next(&r) - .5f) * .08f;
            int k = g * 256;
            most = MAX(most, k);
            tray_px[y * SCR_W + x] = to565(R * k >> 8, G * k >> 8, B * k >> 8, BAYER[y & 3][x & 3]);
        }
    }
    fr.big[0] = MIN(255, (R * most >> 8) + 7) / 8 * 64; fr.big[1] = MIN(255, (G * most >> 8) + 3) / 4 * 64; fr.big[2] = MIN(255, (B * most >> 8) + 7) / 8 * 64;
}
static rect_t join(rect_t a, rect_t b) { return (rect_t){ MIN(a.x0, b.x0), MIN(a.y0, b.y0), MAX(a.x1, b.x1), MAX(a.y1, b.y1) }; }
// A soft ellipse of light or shadow on the tray. Returns the pixels it can change.
static rect_t blob(float x, float y, float rx, float ry, float power, const uint32_t *tint)
{
    int x0 = MAX(0, (int)ceilf((x - rx) / CELL)), x1 = MIN(GW - 1, (int)floorf((x + rx) / CELL)), y0 = MAX(0, (int)ceilf((y - ry) / CELL)), y1 = MIN(GH - 1, (int)floorf((y + ry) / CELL));
    if (x1 < x0 || y1 < y0) return (rect_t){ 9999, 9999, -1, -1 };
    float irx = 1 / rx, iry = 1 / ry;
    float t[3] = { 0 };
    if (tint) { t[0] = (*tint >> 16) * power * (31 * 64 / 255.f); t[1] = (*tint >> 8 & 255) * power * (63 * 64 / 255.f); t[2] = (*tint & 255) * power * (31 * 64 / 255.f); }
    for (int j = y0; j <= y1; j++) {
        float b = (j * CELL - y) * iry, d0 = 1 - b * b;
        for (int i = x0; i <= x1; i++) {
            float a = (i * CELL - x) * irx, d = d0 - a * a;
            if (d <= 0) continue;
            shade_t *s = &shade[j][i];
            if (tint) { float e = d * d; s->r += (int)(t[0] * e); s->g += (int)(t[1] * e); s->b += (int)(t[2] * e); }
            else { int k = (1 - MIN(.94f, d * 1.5f * power)) * 4096; s->m = s->m * k >> 12; s->r = s->r * k >> 12; s->g = s->g * k >> 12; s->b = s->b * k >> 12; }
        }
    }
    return (rect_t){ (x0 - 1) * CELL, (y0 - 1) * CELL, (x1 + 1) * CELL, (y1 + 1) * CELL };
}
static void set_plane(plane_t *p, const float *x, const float *y, float inv, float a, float b, float c)
{
    float e = a - c, f = b - c;
    p->dx = (e * (y[1] - y[2]) + f * (y[2] - y[0])) * inv;
    p->dy = (e * (x[2] - x[1]) + f * (x[0] - x[2])) * inv;
    p->a = c + p->dx * (.5f - x[2]) + p->dy * (.5f - y[2]); // at a pixel's middle
}
static HOT void make_model(model_t *m, const die_t *d, int w, int h, int first) // first: the picture of side 0
{
    static int16_t X[MAX_VERTS], Y[MAX_VERTS];
    static float iz[MAX_VERTS], lx[MAX_VERTS], ly[MAX_VERTS];
    static uint32_t key[MAX_VERTS];
    const m3 *M = &d->m;
    v3 e0 = mul(view.f, -1);
    int n = S.nverts, x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768;
    for (int i = 0; i < n; i++) {
        v3 p = add(d->x, rot(M, S.vert[i].p)), nn = rot(M, S.vert[i].n), e = norm(sub(view.eye, p));
        float x, y;
        iz[i] = see(p, &x, &y);
        X[i] = clampf(x * 16 + 16000, 0, 32000) - 16000; Y[i] = clampf(y * 16 + 16000, 0, 32000) - 16000;
        key[i] = (uint32_t)(X[i] + 32768) << 16 | (uint32_t)(Y[i] + 32768);
        // where it would have to face, seen from the middle, to reflect the light in the same way
        v3 r = norm(add(sub(mul(nn, 2 * dot(nn, e)), e), e0));
        lx[i] = r.x; ly[i] = dot(r, view.u);
        x0 = MIN(x0, X[i]); x1 = MAX(x1, X[i]); y0 = MIN(y0, Y[i]); y1 = MAX(y1, Y[i]);
    }
    m->box = (rect_t){ MAX(0, x0 >> 4), MAX(0, y0 >> 4), MIN(w, (x1 >> 4) + 1), MIN(h, (y1 >> 4) + 1) };
    // outline, for smooth edges
    for (int g = 57; g; g = g == 1 ? 0 : g == 4 ? 1 : g == 10 ? 4 : g == 23 ? 10 : 23) for (int i = g; i < n; i++) { uint32_t k = key[i]; int j = i; for (; j >= g && key[j - g] > k; j -= g) key[j] = key[j - g]; key[j] = k; }
    static uint32_t H[MAX_VERTS * 2 + 2];
    int nh = 0;
#define KX(k) ((int)((k) >> 16))
#define KY(k) ((int)((k) & 65535))
#define TURN(o, a, b) ((KX(a) - KX(o)) * (KY(b) - KY(o)) - (KY(a) - KY(o)) * (KX(b) - KX(o)))
    for (int i = 0; i < n; i++) { while (nh >= 2 && TURN(H[nh - 2], H[nh - 1], key[i]) <= 0) nh--; if (!nh || H[nh - 1] != key[i]) H[nh++] = key[i]; }
    for (int i = n - 2, lo = nh + 1; i >= 0; i--) { while (nh >= lo && TURN(H[nh - 2], H[nh - 1], key[i]) <= 0) nh--; if (H[nh - 1] != key[i]) H[nh++] = key[i]; }
    m->nhull = 0;
    for (int i = 0; i + 1 < nh && m->nhull < MAX_HULL; i++) {
        float ax = (KX(H[i]) - 32768) / 16.f, ay = (KY(H[i]) - 32768) / 16.f, bx = (KX(H[i + 1]) - 32768) / 16.f, by = (KY(H[i + 1]) - 32768) / 16.f, k = inv_sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
        float a = -(by - ay) * k, b = (bx - ax) * k;
        m->hull[m->nhull].a = a; m->hull[m->nhull].b = b; m->hull[m->nhull].c = -a * (ax - .5f) - b * (ay - .5f); m->hull[m->nhull++].inv = fabsf(a) > 1e-4f ? 1 / a : 0;
    }
    m->nshapes = 0;
    for (int i = 0; i < S.npolys; i++) {
        const poly_t *q = &S.poly[i];
        int a = q->v[0], b = q->v[q->n / 3 ? q->n / 3 : 1], c = q->v[q->n * 2 / 3];
        if (q->n == 4) { a = q->v[0]; b = q->v[1]; c = q->v[2]; }
        int area = (X[b] - X[a]) * (Y[c] - Y[a]) - (X[c] - X[a]) * (Y[b] - Y[a]);
        if (area >= 0 || m->nshapes == MAX_SHAPES) continue; // faces away
        shape_t *s = &m->shape[m->nshapes];
        int lo = 32767, hi = -32768, xl = 32767, xh = -32768;
        s->n = q->n; s->face = q->face < 0 ? -1 : q->face + first;
        for (int k = 0; k < q->n; k++) { int v = q->v[k]; s->x[k] = X[v]; s->y[k] = Y[v]; lo = MIN(lo, Y[v]); hi = MAX(hi, Y[v]); xl = MIN(xl, X[v]); xh = MAX(xh, X[v]); }
        s->y0 = MAX(0, (lo + 7) >> 4); s->y1 = MIN(h, (hi + 7) >> 4); // rows whose middle it covers
        if (s->y0 >= s->y1 || (xl + 7) >> 4 >= (xh + 7) >> 4 || xh < 0 || xl > w * 16) continue;
        m->nshapes++;
        const float x[3] = { X[a] / 16.f, X[b] / 16.f, X[c] / 16.f }, y[3] = { Y[a] / 16.f, Y[b] / 16.f, Y[c] / 16.f };
        float inv = 256.f / area;
        set_plane(&s->p[0], x, y, inv, lx[a], lx[b], lx[c]);
        set_plane(&s->p[1], x, y, inv, ly[a], ly[b], ly[c]);
        if (q->face < 0) continue;
        const face_t *f = &S.face[q->face];
        int ka = 0, kb = q->n == 4 ? 1 : MAX(1, q->n / 3), kc = q->n == 4 ? 2 : q->n * 2 / 3;
        set_plane(&s->p[2], x, y, inv, iz[a], iz[b], iz[c]);
        for (int k = 0; k < 2; k++) set_plane(&s->p[3 + k], x, y, inv, f->edge[ka][k] * iz[a], f->edge[kb][k] * iz[b], f->edge[kc][k] * iz[c]);
        if (!(tex.made >> s->face & 1)) make_face(s->face);
    }
}
static void use_style(const dice_set_t *look, int sides)
{
    static const uint8_t SIZE[] = { [4] = 224, [6] = 200, [8] = 192, [10] = 176, [12] = 144, [20] = 128, [PERCENT] = 142 };
    style_t L = style(look);
    make_solid(sides == PERCENT ? 10 : sides);
    if (tex.sides == sides && !memcmp(&tex.st, &L, sizeof L)) return;
    if (tex.sides != sides || tex.st.body != L.body || tex.st.ink != L.ink || tex.st.letters != L.letters || tex.st.tex != L.tex) tex.made = 0;
    if (tex.st.tray != L.tray) make_tray(L.tray);
    tex.st = L; tex.sides = sides; tex.N = SIZE[sides];
    fr.all = true;
}
void dice_use(const dice_set_t *s)
{
    const int count = s->sides == PERCENT ? 2 : s->count, sides = s->sides == PERCENT ? 10 : s->sides;
    if (s->sides != W.sides || count != W.count) {
        static const float FOOT[] = { [4] = 4.4f, [6] = 4, [8] = 4.4f, [10] = 4.8f, [12] = 5.6f, [20] = 5.4f };
        make_solid(sides);
        W.sides = s->sides; W.count = count;
        W.unit = MIN(72, sqrtf(SCR_W * .88f * TRAY_H * .8f * .3f / (count * FOOT[sides]))); // 70% of the tray stays open
        W.hx = SCR_W / 2.f / W.unit * .88f; W.hy = TRAY_H / 2.f / W.unit * .8f;
        put_down();
        fr.all = true;
    }
}
int dice_frame(const dice_set_t *look, int size, float turn, rect_t *out)
{
    int n = 0, sides = look->sides;
    seed ^= (uint32_t)(turn * 1e4f) * 2654435761u; // the moment of a touch decides the throw
    use_style(look, sides);
    if (fr.size != size) { fr.size = size; fr.all = true; }
    fr.tray = !size;
    float tilt = size ? .62f : .36f, unit = size ? 48 * size / 176.f : W.unit;
    int w = size ? size : SCR_W, h = size ? size : TRAY_H;
    if (again) { again = false; fr.all = true; }
    look_from(tilt, unit * 15, w / 2.f, h / 2.f);
    make_light(&tex.st, tilt);
    static die_t show;
    const die_t *D = die;
    if (size) { show.x = V(0, 0, .6f); show.q[0] = cosf(turn / 2); show.q[3] = sinf(turn / 2); show.m = qmat(show.q); D = &show; }
    fr.n = size ? 1 : W.count;
    fr.half = sides != PERCENT && tex.N * .8f > unit * 2 * (sides == 6 ? 1 : sides == 4 ? 1.666f : sides == 8 ? 1.32f : sides == 10 ? 1.3f : .92f);
    bool moved[MAX_DICE], any = fr.all || fr.nlast != fr.n, fast = dice_fast && !size, other = fr.fast != fast;
    fr.fast = fast;
    for (int i = 0; i < fr.n; i++) {
        float at[7] = { D[i].x.x, D[i].x.y, D[i].x.z, D[i].q[0], D[i].q[1], D[i].q[2], D[i].q[3] };
        moved[i] = fr.all || other || i >= fr.nlast || memcmp(at, fr.at[i], sizeof at);
        any |= moved[i];
        memcpy(fr.at[i], at, sizeof at);
    }
    if (!any) return 0;
    for (int i = 0; i < fr.nlast; i++) fr.last[i] = fr.area[i];
    int nlast = fr.nlast;
    if (fr.tray) for (int i = 0; i < GW * GH; i++) (&shade[0][0])[i] = (shade_t){ PLAIN / 2, 0, 0, 0 };
    for (int i = 0; i < fr.n; i++) {
        rect_t a = { 9999, 9999, -1, -1 };
        if (fr.tray) {
            float up = MAX(0, D[i].x.z - 1), x, y;
            if (tex.st.glow) { see(V(D[i].x.x, D[i].x.y, 0), &x, &y); a = blob(x, y, unit * 2.6f, unit * 2.4f, .32f / (1 + up * .5f), &tex.st.edge); }
            see(V(D[i].x.x + .28f + up * .3f, D[i].x.y - .26f - up * .24f, 0), &x, &y);
            a = join(a, blob(x, y, unit * (1.62f + up * .18f), unit * (1.55f + up * .18f), 1 / (1 + up * .4f), 0));
        }
        if (moved[i]) { if (D == die) die[i].m = qmat(die[i].q); make_model(&model[i], &D[i], w, h, sides == PERCENT ? i * 10 : 0); }
        a = join(a, model[i].box);
        fr.area[i] = a = (rect_t){ MAX(0, a.x0), MAX(0, a.y0), MIN(w, a.x1), MIN(h, a.y1) };
        fr.order[i] = i;
        if (moved[i] && !fr.all) { if (i < nlast) out[n++] = fr.last[i]; out[n++] = a; }
    }
    if (!fr.all) for (int i = fr.n; i < nlast; i++) out[n++] = fr.last[i];
    fr.nlast = fr.n;
    if (fr.all) { out[0] = (rect_t){ 0, 0, w, h }; n = 1; fr.all = false; }
    for (int i = 1; i < fr.n; i++) for (int j = i; j > 0; j--) { // far ones first
        v3 a = sub(D[fr.order[j]].x, view.eye), b = sub(D[fr.order[j - 1]].x, view.eye);
        if (dot(a, a) <= dot(b, b)) break;
        int t = fr.order[j]; fr.order[j] = fr.order[j - 1]; fr.order[j - 1] = t;
    }
    if (!fr.tray) return n;
    for (int i = 0; i < GW * GH; i++) { // never brighter than a pixel can hold
        shade_t *s = &shade[0][0] + i;
        s->r = MIN(s->r, 1984 - (fr.big[0] * s->m >> 13)); s->g = MIN(s->g, 4032 - (fr.big[1] * s->m >> 13)); s->b = MIN(s->b, 1984 - (fr.big[2] * s->m >> 13));
        s->m = MAX(s->m, 64) * 2; if (s->r | s->g | s->b) s->m = MIN(s->m, PLAIN - 1); // PLAIN means no added light either
        s->r = s->r * 16 + 64; s->g = s->g * 8 + 64; s->b = s->b * 16 + 64; // the small extra keeps rounding from going below nothing
    }
    memset(hidden, 0, sizeof hidden);
    for (int i = 0; i < fr.n; i++) { // the tray needs no drawing where a die covers it
        const model_t *m = &model[i];
        for (int y = (m->box.y0 + CELL - 1) / CELL; y <= m->box.y1 / CELL && y < GH; y++) for (int x = (m->box.x0 + CELL - 1) / CELL; x <= m->box.x1 / CELL && x < GW; x++) {
            bool in = true;
            for (int k = 0; k < m->nhull && in; k++) in = m->hull[k].a * x * CELL + m->hull[k].b * y * CELL + m->hull[k].c > 2;
            if (in) hidden[y][x] |= 1 << i;
        }
    }
    return n;
}
bool dice_bake(const dice_set_t *look)
{
    if (!pool) return false;
    use_style(look, look->sides);
    for (int i = 0; i < S.nfaces * (tex.sides == PERCENT ? 2 : 1); i++) if (!(tex.made >> i & 1)) { make_face(i); return true; }
    return false;
}

/* ---------- drawing, on both cores at once ---------- */
// Eight pixels at a time. The arithmetic of the plain and the vector form is the same, so the PC test covers both.
#define ALIGN16 __attribute__((aligned(16)))
#define X8(a) { a, a, a, a, a, a, a, a }
#define DITHER(a, b, c, d) { { (a) * 64, (b) * 64, (c) * 64, (d) * 64, (a) * 64, (b) * 64, (c) * 64, (d) * 64 }, { (a) * 32, (b) * 32, (c) * 32, (d) * 32, (a) * 32, (b) * 32, (c) * 32, (d) * 32 } }
#define DITHER4 DITHER(0, 8, 2, 10), DITHER(12, 4, 14, 6), DITHER(3, 11, 1, 9), DITHER(15, 7, 13, 5)
static const DRAM_ATTR int16_t ALIGN16 STIR[12][2][8] = { DITHER4, DITHER4, DITHER4 }; // the pattern of BAYER, for whole and for halved steps
#ifdef ESP_PLATFORM
static const DRAM_ATTR int16_t ALIGN16 COUNT8[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
#endif
static inline int top16(int v) { return v > 32767 ? 32767 : v; }

// One 8 x 8 cell of the tray. first: m r g b at the top left, then their steps to the right; down: how those change per row.
typedef struct { int16_t first[4][2], down[4][2]; } cell_ramp_t;
static HOT void tray_cell(uint16_t *o, int stride, const uint16_t *s, const cell_ramp_t *c, const int16_t (*stir)[2][8], int rows)
{
#ifdef ESP_PLATFORM
    static const DRAM_ATTR uint16_t M[8] = { 0xF800, 0x7C00, 0xFC00, 0x7E00, 0xF800, 0x7C00 };
    int16_t ALIGN16 v[8][8];
    int16_t *vp = v[0];
    const int16_t *cp = c->first[0], *dp = stir[0][0];
    const uint16_t *mp = M;
    int n = 8, so = stride * 2, ss = SCR_W * 2;
    __asm__ volatile(
        "ssai 0\n"
        "ee.vld.128.ip q7, %[iota], 0\n"
        "1:\n"
        "ee.vldbc.16.ip q0, %[c], 2\n"
        "ee.vldbc.16.ip q1, %[c], 2\n"
        "ee.vmul.s16 q1, q1, q7\n"
        "ee.vadds.s16 q0, q0, q1\n"
        "ee.vst.128.ip q0, %[v], 16\n"
        "addi %[n], %[n], -1\n"
        "bnez %[n], 1b\n"
        "addi %[v], %[v], -128\n"
        "ee.vld.128.ip q4, %[v], 16\n"
        "ee.vld.128.ip q5, %[v], 16\n"
        "ee.vld.128.ip q6, %[v], 16\n"
        "ee.vld.128.ip q7, %[v], 16\n"
        "2:\n"
        "ee.vld.128.ip q0, %[s], 0\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q1, q0, q3\n"
        "ssai 15\n" // red
        "ee.vmul.u16 q1, q1, q4\n"
        "ee.vadds.s16 q1, q1, q5\n"
        "ee.vld.128.ip q2, %[d], 16\n"
        "ee.vadds.s16 q1, q1, q2\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q1, q1, q3\n"
        "ssai 1\n"
        "ee.vsl.32 q1, q1\n"
        "ssai 5\n" // green
        "ee.vsl.32 q2, q0\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q2, q2, q3\n"
        "ssai 15\n"
        "ee.vmul.u16 q2, q2, q4\n"
        "ee.vadds.s16 q2, q2, q6\n"
        "ee.vld.128.ip q3, %[d], -16\n"
        "ee.vadds.s16 q2, q2, q3\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q2, q2, q3\n"
        "ssai 4\n"
        "ee.vsr.32 q2, q2\n"
        "ee.orq q1, q1, q2\n"
        "ssai 11\n" // blue
        "ee.vsl.32 q2, q0\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q2, q2, q3\n"
        "ssai 15\n"
        "ee.vmul.u16 q2, q2, q4\n"
        "ee.vadds.s16 q2, q2, q7\n"
        "ee.vld.128.ip q3, %[d], 32\n"
        "ee.vadds.s16 q2, q2, q3\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q2, q2, q3\n"
        "ssai 10\n"
        "ee.vsr.32 q2, q2\n"
        "ee.orq q1, q1, q2\n"
        "addi %[m], %[m], -12\n"
        "ee.vst.128.ip q1, %[o], 0\n"
        "ee.vld.128.ip q0, %[v], 16\n" // on to the next row
        "ee.vadds.s16 q4, q4, q0\n"
        "ee.vld.128.ip q0, %[v], 16\n"
        "ee.vadds.s16 q5, q5, q0\n"
        "ee.vld.128.ip q0, %[v], 16\n"
        "ee.vadds.s16 q6, q6, q0\n"
        "ee.vld.128.ip q0, %[v], -48\n"
        "ee.vadds.s16 q7, q7, q0\n"
        "add %[o], %[o], %[so]\n"
        "add %[s], %[s], %[ss]\n"
        "addi %[rows], %[rows], -1\n"
        "bnez %[rows], 2b\n"
        : [o] "+a"(o), [s] "+a"(s), [c] "+a"(cp), [v] "+a"(vp), [d] "+a"(dp), [m] "+a"(mp), [n] "+a"(n), [rows] "+a"(rows)
        : [iota] "a"(COUNT8), [so] "a"(so), [ss] "a"(ss) : "memory");
}
static __attribute__((unused)) void tray_cell_plain(uint16_t *o, int stride, const uint16_t *s, const cell_ramp_t *c, const int16_t (*stir)[2][8], int rows)
{
#endif
    for (int y = 0; y < rows; y++, o += stride, s += SCR_W) for (int x = 0; x < 8; x++) {
        int v[4], p = s[x];
        for (int e = 0; e < 4; e++) v[e] = c->first[e][0] + c->first[e][1] * x + (c->down[e][0] + c->down[e][1] * x) * y;
        int r = top16(((p & 0xF800) * v[0] >> 15) + v[1] + stir[y][0][x]), g = top16(((p << 5 & 0xFC00) * v[0] >> 15) + v[2] + stir[y][1][x]), b = top16(((p << 11 & 0xF800) * v[0] >> 15) + v[3] + stir[y][0][x]);
        o[x] = (r & 0x7C00) << 1 | (g & 0x7E00) >> 4 | (b & 0x7C00) >> 10;
    }
}

// Light on eight pixels of a side. p: brightness (16 for each 1/256), red, green and blue on top, each with its step.
static HOT void light_block(uint16_t *o, const uint16_t *c, const uint16_t *glow, const int16_t *p, const int16_t *stir)
{
#ifdef ESP_PLATFORM
    static const DRAM_ATTR uint16_t M[12] = { 4592, 0xF800, 0x3FFF, 0x3E00, 0xFC00, 0x3FFF, 0x3F00, 0xF800, 0x3FFF, 0x3E00 };
    const uint16_t *mp = M;
    __asm__ volatile(
        "ssai 0\n"
        "ee.vld.128.ip q7, %[iota], 0\n"
        "ee.vldbc.16.ip q4, %[p], 2\n"
        "ee.vldbc.16.ip q5, %[p], 2\n"
        "ee.vmul.s16 q5, q5, q7\n"
        "ee.vadds.s16 q4, q4, q5\n"
        "ee.vldbc.16.ip q6, %[m], 2\n"
        "beqz %[g], 1f\n"
        "ee.vld.128.ip q5, %[g], 0\n"
        "ee.vsubs.s16 q6, q6, q4\n"
        "ssai 8\n"
        "ee.vmul.s16 q5, q5, q6\n"
        "ee.vadds.s16 q4, q4, q5\n"
        "1:\n"
        "ee.vld.128.ip q0, %[c], 0\n"
        "ee.vld.128.ip q6, %[d], 0\n"
        "ssai 14\n" // red
        "ee.vldbc.16.ip q1, %[m], 2\n"
        "ee.andq q1, q0, q1\n"
        "ee.vmul.u16 q1, q1, q4\n"
        "ee.vldbc.16.ip q2, %[p], 2\n"
        "ee.vldbc.16.ip q3, %[p], 2\n"
        "ssai 0\n"
        "ee.vmul.s16 q3, q3, q7\n"
        "ee.vadds.s16 q2, q2, q3\n"
        "ee.vadds.s16 q1, q1, q2\n"
        "ee.vadds.s16 q1, q1, q6\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.vmin.s16 q1, q1, q3\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q1, q1, q3\n"
        "ssai 2\n"
        "ee.vsl.32 q1, q1\n"
        "ssai 5\n" // green
        "ee.vsl.32 q5, q0\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q5, q5, q3\n"
        "ssai 14\n"
        "ee.vmul.u16 q5, q5, q4\n"
        "ee.vldbc.16.ip q2, %[p], 2\n"
        "ee.vldbc.16.ip q3, %[p], 2\n"
        "ssai 0\n"
        "ee.vmul.s16 q3, q3, q7\n"
        "ee.vadds.s16 q2, q2, q3\n"
        "ee.vadds.s16 q5, q5, q2\n"
        "ee.vadds.s16 q5, q5, q6\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.vmin.s16 q5, q5, q3\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q5, q5, q3\n"
        "ssai 3\n"
        "ee.vsr.32 q5, q5\n"
        "ee.orq q1, q1, q5\n"
        "ssai 11\n" // blue
        "ee.vsl.32 q5, q0\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q5, q5, q3\n"
        "ssai 14\n"
        "ee.vmul.u16 q5, q5, q4\n"
        "ee.vldbc.16.ip q2, %[p], 2\n"
        "ee.vldbc.16.ip q3, %[p], 2\n"
        "ssai 0\n"
        "ee.vmul.s16 q3, q3, q7\n"
        "ee.vadds.s16 q2, q2, q3\n"
        "ee.vadds.s16 q5, q5, q2\n"
        "ee.vadds.s16 q5, q5, q6\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.vmin.s16 q5, q5, q3\n"
        "ee.vldbc.16.ip q3, %[m], 2\n"
        "ee.andq q5, q5, q3\n"
        "ssai 9\n"
        "ee.vsr.32 q5, q5\n"
        "ee.orq q1, q1, q5\n"
        "ee.vst.128.ip q1, %[o], 0\n"
        : [o] "+a"(o), [c] "+a"(c), [g] "+a"(glow), [p] "+a"(p), [d] "+a"(stir), [m] "+a"(mp)
        : [iota] "a"(COUNT8) : "memory");
}
static __attribute__((unused)) void light_block_plain(uint16_t *o, const uint16_t *c, const uint16_t *glow, const int16_t *p, const int16_t *stir)
{
#endif
    for (int x = 0; x < 8; x++) {
        int l = p[0] + p[1] * x, q = c[x];
        if (glow) l += glow[x] * (4592 - l) >> 8;
        int r = ((q & 0xF800) * l >> 14) + p[2] + p[3] * x + stir[x], g = ((q << 5 & 0xFC00) * l >> 14) + p[4] + p[5] * x + stir[x], b = ((q << 11 & 0xF800) * l >> 14) + p[6] + p[7] * x + stir[x];
        o[x] = (MIN(r, 0x3FFF) & 0x3E00) << 2 | (MIN(g, 0x3FFF) & 0x3F00) >> 3 | (MIN(b, 0x3FFF) & 0x3E00) >> 9;
    }
}

static HOT void draw_tray(uint16_t *px, int stride, rect_t c) // px is where pixel 0, 0 would be
{
    for (int y = c.y0, end; y < c.y1; y = end) {
        int row = y / CELL, fy = y % CELL;
        end = MIN(c.y1, (row + 1) * CELL);
        for (int i = c.x0 / CELL; i * CELL < c.x1; i++) {
            if (hidden[row][i] & hidden[row][i + 1] & hidden[row + 1][i] & hidden[row + 1][i + 1]) continue;
            const int16_t *a = &shade[row][i].m, *b = &shade[row][i + 1].m, *d = &shade[row + 1][i].m, *e = &shade[row + 1][i + 1].m;
            int x0 = MAX(c.x0, i * CELL), x1 = MIN(c.x1, (i + 1) * CELL);
            uint16_t *o = px + y * stride + i * CELL;
            const uint16_t *s = tray_px + y * SCR_W + i * CELL;
            if (a[0] == PLAIN && b[0] == PLAIN && d[0] == PLAIN && e[0] == PLAIN) {
                for (int q = y; q < end; q++, o += stride, s += SCR_W) for (int x = x0; x < x1; x++) o[x - i * CELL] = s[x - i * CELL];
                continue;
            }
            cell_ramp_t r;
            for (int k = 0; k < 4; k++) {
                int right = (b[k] - a[k]) >> 3, down = (d[k] - a[k]) >> 3, more = (((e[k] - d[k]) >> 3) - right) >> 3;
                r.down[k][0] = down; r.down[k][1] = more;
                r.first[k][0] = a[k] + down * fy; r.first[k][1] = right + more * fy;
            }
            if (x1 - x0 == CELL && !((uintptr_t)o & 15) && !(stride & 7)) { tray_cell(o, stride, s, &r, STIR + (y & 3), end - y); continue; }
            uint16_t ALIGN16 t[CELL * CELL]; // at the edge of what is drawn
            tray_cell(t, CELL, s, &r, STIR + (y & 3), end - y);
            for (int q = 0; q < end - y; q++, o += stride) for (int x = x0 - i * CELL; x < x1 - i * CELL; x++) o[x] = t[q * CELL + x];
        }
    }
}
static inline __attribute__((always_inline)) uint32_t wide(uint32_t c) { return (c | c << 16) & 0x07E0F81F; }
static void light_at(float x, float y, int32_t *o) // the units of light_block, with four more bits
{
    x = clampf(x, -1, 1); y = clampf(y, -1, 1);
    int u = (int)((x * (LIT / 2.f - 1) + (LIT - 1) / 2.f) * 256), v = (int)((y * (LIT / 2.f - 1) + (LIT - 1) / 2.f) * 256);
    u = clampi(u, 0, (LIT - 1) * 256 - 1); v = clampi(v, 0, (LIT - 1) * 256 - 1);
    const lit_t *a = &lit[(v >> 8) * LIT + (u >> 8)], *b = a + LIT;
    u &= 255; v &= 255;
    int k3 = u * v >> 8, k1 = u - k3, k2 = v - k3, k0 = 256 - u - v + k3;
    o[0] = a[0].l * k0 + a[1].l * k1 + b[0].l * k2 + b[1].l * k3;
    o[1] = (a[0].r * k0 + a[1].r * k1 + b[0].r * k2 + b[1].r * k3) + 256;
    o[2] = (a[0].g * k0 + a[1].g * k1 + b[0].g * k2 + b[1].g * k3) / 2 + 256;
    o[3] = (a[0].b * k0 + a[1].b * k1 + b[0].b * k2 + b[1].b * k3) + 256;
}
// Picks the colours for n pixels. While dice move, a small regular jitter takes the place of blending four neighbours.
static inline __attribute__((always_inline)) void pick(uint16_t *c, uint16_t *g, const uint16_t *T, const uint8_t *E, int N, int n, int U, int V, int du, int dv, int odd, bool glow, bool fast)
{
    if (fast) {
        int ju = odd & 1 ? 32768 : -32768, jv = odd >> 1 & 1 ? ju : -ju;
        U += 32768 + ju / 2; V += 32768 + jv / 2;
        for (int i = 0; i < n; i++) {
            int at = (V >> 16) * N + (U >> 16);
            c[i] = T[at];
            if (glow) g[i] = E[at];
            U += du - ju; V += dv - jv;
            ju = -ju; jv = -jv;
        }
    } else for (int i = 0; i < n; i++, U += du, V += dv) {
        int at = (V >> 16) * N + (U >> 16);
        const uint16_t *t = T + at;
        uint32_t fu = U >> 11 & 31, fv = V >> 11 & 31, k3 = fu * fv >> 5, k1 = fu - k3, k2 = fv - k3, k0 = 32 - fu - k2;
        uint32_t w = (wide(t[0]) * k0 + wide(t[1]) * k1 + wide(t[N]) * k2 + wide(t[N + 1]) * k3 + 0x02008010) >> 5 & 0x07E0F81F;
        c[i] = w | w >> 16;
        if (glow) g[i] = E[at];
    }
}
static __attribute__((noinline)) HOT void pick_fast(uint16_t *c, uint16_t *g, const uint16_t *T, const uint8_t *E, int N, int n, int U, int V, int du, int dv, int odd) { pick(c, g, T, E, N, n, U, V, du, dv, odd, false, true); }
static __attribute__((noinline)) HOT void pick_fast_glow(uint16_t *c, uint16_t *g, const uint16_t *T, const uint8_t *E, int N, int n, int U, int V, int du, int dv, int odd) { pick(c, g, T, E, N, n, U, V, du, dv, odd, true, true); }
static __attribute__((noinline)) HOT void pick_fine(uint16_t *c, uint16_t *g, const uint16_t *T, const uint8_t *E, int N, int n, int U, int V, int du, int dv, int odd) { if (E) pick(c, g, T, E, N, n, U, V, du, dv, odd, true, false); else pick(c, g, T, E, N, n, U, V, du, dv, odd, false, false); }

#define BLOCK 16 // light is worked out every 16 pixels and is straight between
typedef struct { uint16_t c[SCR_W + 16], glow[SCR_W + 16], out[SCR_W + 16]; int32_t node[2][SCR_W / BLOCK + 2][4]; } __attribute__((aligned(16))) row_buf_t;
static row_buf_t row_buf[2];

static HOT void draw_side(const shape_t *s, uint16_t *px, int stride, rect_t c, int y0, int y1, const int16_t *L, const int16_t *R, row_buf_t *B)
{
    const plane_t *p = s->p;
    const int half = fr.half, N = half ? tex.N / 2 : tex.N, lim = ((N - 1) << 16) - 1;
    const uint16_t *T = tex_px(s->face, half);
    const uint8_t *E = tex.st.glow ? tex_em(s->face, half) : 0;
    const float n16 = N * 65536.f, top = lim;
    void (*const picker)(uint16_t *, uint16_t *, const uint16_t *, const uint8_t *, int, int, int, int, int, int, int) = !fr.fast ? pick_fine : E ? pick_fast_glow : pick_fast;
    for (int y = y0, end; y < y1; y = end) {
        int row = y / BLOCK, lo = 9999, hi = -9999;
        end = MIN(y1, (row + 1) * BLOCK);
        for (int q = y; q < end; q++) if (L[q] < R[q]) { lo = MIN(lo, L[q]); hi = MAX(hi, R[q]); }
        lo = MAX(lo, c.x0); hi = MIN(hi, c.x1);
        if (lo >= hi) continue;
        int i0 = lo / BLOCK, i1 = (hi - 1) / BLOCK + 1;
        for (int k = 0; k < 2; k++) {
            float Y = (row + k) * BLOCK, a = p[0].a + p[0].dy * Y, b = p[1].a + p[1].dy * Y;
            for (int i = i0; i <= i1; i++) light_at(a + p[0].dx * i * BLOCK, b + p[1].dx * i * BLOCK, B->node[k][i]);
        }
        for (int q = y; q < end; q++) {
            int xs = L[q], xe = R[q], a = MAX(xs, c.x0), b = MIN(xe, c.x1);
            if (a >= b) continue;
            // texture: exact every 16 pixels, counted from the row's own start, so it does not matter how the picture is cut up
            int x = xs + ((a - xs) & ~15);
            float w2 = p[2].a + p[2].dy * q + p[2].dx * x, w3 = p[3].a + p[3].dy * q + p[3].dx * x, w4 = p[4].a + p[4].dy * q + p[4].dx * x, z = inverse(w2) * n16;
            int u = (int)clampf(w3 * z - 32768, 0, top), v = (int)clampf(w4 * z - 32768, 0, top);
            while (x < b) {
                int m = MIN(16, xe - x), u1, v1, du, dv;
                w2 += p[2].dx * m; w3 += p[3].dx * m; w4 += p[4].dx * m;
                z = inverse(w2) * n16;
                u1 = (int)clampf(w3 * z - 32768, 0, top); v1 = (int)clampf(w4 * z - 32768, 0, top);
                if (m == 16) { du = (u1 - u) >> 4; dv = (v1 - v) >> 4; } else { du = (u1 - u) / m; dv = (v1 - v) / m; }
                int f = MAX(a - x, 0), n = MIN(x + m, b) - x - f;
                picker(B->c + x + f, B->glow + x + f, T, E, N, n, u + du * f, v + dv * f, du, dv, ((x + f + q) & 1) | (q & 1) << 1);
                x += m; u = u1; v = v1;
            }
            int fy = q - row * BLOCK;
            for (int i = a / BLOCK; i * BLOCK < b; i++) {
                int16_t r[2][8];
                for (int e = 0; e < 4; e++) {
                    int l = B->node[0][i][e], m = B->node[0][i + 1][e];
                    l += (B->node[1][i][e] - l) * fy >> 4; m += (B->node[1][i + 1][e] - m) * fy >> 4;
                    int d = (m - l) >> 8;
                    r[0][e * 2] = l >> 4; r[1][e * 2] = (l >> 4) + d * 8; r[0][e * 2 + 1] = r[1][e * 2 + 1] = d;
                }
                for (int k = 0; k < 2; k++) {
                    int at = i * BLOCK + k * 8;
                    if (at < b && at + 8 > a) light_block(B->out + at, B->c + at, E ? B->glow + at : 0, r[k], STIR[q & 3][1]);
                }
            }
            uint16_t *o = px + q * stride;
            for (x = a; x < b; x++) o[x] = B->out[x];
        }
    }
}
#define TOWARDS(e, ax, ay) ((e).a * (ax) + (e).b * (ay) + (e).c)
#define SOFT 1500
typedef struct { uint16_t *o, was; uint8_t cover; } soft_t;
EXT_RAM_BSS_ATTR static soft_t soft_[2][SOFT];
static int16_t span_[2][2][SCR_H]; // left and right end of each row

static HOT void draw_die(const model_t *m, uint16_t *px, int stride, rect_t c)
{
    c = (rect_t){ MAX(c.x0, m->box.x0), MAX(c.y0, m->box.y0), MIN(c.x1, m->box.x1), MIN(c.y1, m->box.y1) };
    if (c.x0 >= c.x1 || c.y0 >= c.y1) return;
    const int core = CORE();
    soft_t *soft = soft_[core];
    int ns = 0;
    for (int y = c.y0; y < c.y1; y++) { // note what lies below pixels the outline crosses
        float a = -1e6f, b = -1e6f, d = 1e6f, e = 1e6f, flat = 1;
        for (int k = 0; k < m->nhull; k++) {
            float q = m->hull[k].b * y + m->hull[k].c, i = m->hull[k].inv;
            if (i == 0) { flat = MIN(flat, q); continue; }
            float x = -(q + .06f) * i, x2 = x + 1.06f * i;
            if (i > 0) { if (x > a) a = x; if (x2 > b) b = x2; } else { if (x < d) d = x; if (x2 < e) e = x2; }
        }
        if (d < a || flat < -.06f) continue;
        int x0 = MAX(c.x0, (int)ceilf(a)), x1 = MIN(c.x1 - 1, (int)floorf(d)), in0 = (int)ceilf(b), in1 = (int)floorf(e);
        if (flat < 1) in0 = 9999;
        uint16_t *o = px + y * stride;
        for (int x = x0; x <= x1; x++) {
            if (x >= in0 && x <= in1) { x = in1; continue; }
            float w = flat;
            for (int k = 0; k < m->nhull; k++) { float q = TOWARDS(m->hull[k], x, y); if (q < w) w = q; }
            if (ns < SOFT && w < 1) soft[ns++] = (soft_t){ o + x, o[x], w > 0 ? (int)(w * 32) : 0 };
        }
    }
    int16_t *L = span_[core][0], *R = span_[core][1];
    for (const shape_t *s = m->shape; s < m->shape + m->nshapes; s++) {
        int y0 = MAX(s->y0, c.y0), y1 = MIN(s->y1, c.y1);
        if (y0 >= y1) continue;
        for (int k = 0; k < s->n; k++) { // corners run clockwise as seen, so edges going up are on the left
            int j = k + 1 == s->n ? 0 : k + 1, ax = s->x[k], ay = s->y[k], bx = s->x[j], by = s->y[j];
            if (ay == by) continue;
            int16_t *o = by > ay ? L : R;
            if (ay > by) { int t = ax; ax = bx; bx = t; t = ay; ay = by; by = t; }
            int a = MAX(y0, (ay + 7) >> 4), b = MIN(y1, (by + 7) >> 4);
            if (a >= b) continue;
            int step = ((bx - ax) * 4096) / (by - ay), X = ax * 4096 + step * (a * 16 + 8 - ay) + 32767;
            for (step *= 16; a < b; a++, X += step) o[a] = X >> 16;
        }
        if (s->face >= 0) { draw_side(s, px, stride, c, y0, y1, L, R, &row_buf[core]); continue; }
        const float half_n = LIT / 2.f - 1; // the rounded rim: its lit colours are ready to look up
        const int du = (int)(clampf(s->p[0].dx * half_n, -LIT, LIT) * 65536), dv = (int)(clampf(s->p[1].dx * half_n, -LIT, LIT) * 65536);
        for (int y = y0; y < y1; y++) {
            int a = MAX(L[y], c.x0), b = MIN(R[y], c.x1);
            if (a >= b) continue;
            uint16_t *o = px + y * stride;
            int u = (int)((clampf(s->p[0].a + s->p[0].dy * y + s->p[0].dx * a, -1, 1) * half_n + LIT / 2.f) * 65536), v = (int)((clampf(s->p[1].a + s->p[1].dy * y + s->p[1].dx * a, -1, 1) * half_n + LIT / 2.f) * 65536);
            for (; a < b; a++, u += du, v += dv) o[a] = rim_lit[clampi(v >> 16, 0, LIT - 1) * LIT + clampi(u >> 16, 0, LIT - 1)];
        }
    }
    for (int i = 0; i < ns; i++) {
        uint32_t k = soft[i].cover, a = wide(*soft[i].o), b = wide(soft[i].was), v = (a * k + b * (32 - k)) >> 5 & 0x07E0F81F;
        *soft[i].o = v | v >> 16;
    }
}
static rect_t panel;
void dice_panel(rect_t r) { panel = r; }
void dice_draw(const op_t *op, const strip_t *d, rect_t c)
{
    int ox = op->p[0], oy = op->p[1], R = op->p[4], alpha = op->alpha;
    int w = fr.tray ? SCR_W : fr.size, h = fr.tray ? TRAY_H : fr.size;
    uint16_t *px = d->px - d->r.x0 + ox + (oy - d->r.y0) * d->stride;
    rect_t q = { MAX(c.x0 - ox, 0), MAX(c.y0 - oy, 0), MIN(c.x1 - ox, w), MIN(c.y1 - oy, h) };
    if (q.x0 >= q.x1 || q.y0 >= q.y1) return;
    if (R) { // while the app opens: stay inside the panel's round corners
        for (int y = c.y0; y < c.y1; y++) {
            float e = MAX(panel.y0 + R - y - .5f, y + .5f - panel.y1 + R);
            int in = e > 0 ? (int)ceilf(R - sqrtf(MAX(0, R * R - e * e))) + 1 : 0, y1 = y + 1;
            if (e <= 0) y1 = MAX(y1, MIN(c.y1, panel.y1 - R));
            op_t o = *op;
            o.p[4] = 0;
            rect_t row = { MAX(c.x0, panel.x0 + in), y, MIN(c.x1, panel.x1 - in), y1 };
            if (row.x0 < row.x1) dice_draw(&o, d, row);
            y = y1 - 1;
        }
        return;
    }
    if (fr.tray) draw_tray(px, d->stride, q); else for (int y = q.y0; y < q.y1; y++) memset(px + y * d->stride + q.x0, 0, (q.x1 - q.x0) * 2);
    for (int i = 0; i < fr.n; i++) draw_die(&model[fr.order[i]], px, d->stride, q);
    if (alpha < 255) for (int y = q.y0; y < q.y1; y++) for (int x = q.x0; x < q.x1; x++) { uint16_t *o = px + y * d->stride + x; uint32_t v = wide(*o) * (alpha >> 3) >> 5 & 0x07E0F81F; *o = v | v >> 16; }
}

bool dice_init(const void *bin, void *(*alloc)(size_t))
{
    const uint8_t *b = bin, *p;
    uint32_t nf, ni, at;
    memcpy(&nf, b + 4, 4); memcpy(&ni, b + 8, 4);
    if (memcmp(b, "DIC2", 4)) return false;
    p = b + 16 + nf * 20 + ni * 8;
    for (int f = 0; f < DICE_LETTERS; f++) {
        memcpy(&eight[f], p, 4); p += 4;
        for (int i = 0; i < NUMS; i++, p += 20) {
            num_t *n = &num[f][i];
            n->w = p[0] | p[1] << 8; n->h = p[2] | p[3] << 8;
            memcpy(&n->cy, p + 4, 4); memcpy(&n->s, p + 8, 4); memcpy(&n->wide, p + 12, 4); memcpy(&at, p + 16, 4);
            n->px = b + at;
        }
    }
    work = alloc(WORK_N * WORK_N * 4); plane = alloc(WORK_N * WORK_N); plane2 = alloc(WORK_N * WORK_N);
    tray_px = alloc(SCR_W * TRAY_H * 2); lit = alloc(LIT * LIT * sizeof(lit_t)); rim_lit = alloc(LIT * LIT * 2);
    return work && plane && plane2 && tray_px && lit && rim_lit;
}
void fast_test(bool f) { dice_fast = f; }
void dice_place(int i, const float *p, bool settled) // for tests
{
    die[i].x = V(p[0], p[1], p[2]); memcpy(die[i].q, p + 3, 16); die[i].m = qmat(die[i].q); W.settled = settled; fr.all = true;
}
