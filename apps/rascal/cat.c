// The cat, built again for every picture from tubes and balls. Its own units: y up from the feet, z forward, 58 to a world unit.
#include "scene.h"
#define SIDES 14
#define RINGS 16
typedef struct { v3 p; float b, nv; } vert_t;
static APP_SLOW vert_t grid[RINGS][SIDES + 1];
static APP_SLOW float ring_sin[3][SIDES + 1], ring_cos[3][SIDES + 1]; // for 7, 10 and 14 sides
static const int COUNT[3] = { 7, 10, 14 };
APP_SLOW uint16_t fur[3 * 64];
static light_t L;
static struct { v3 at; float s, cy, sy, ct, st, lean; const pose_t *po; } C;
static const float FUR[3][3] = { { 255, 146, 38 }, { 160, 60, 6 }, { 255, 240, 214 } };

void cat_colours(const light_t *l)
{
    L = *l;
    for (int m = 0; m < 3; m++) for (int i = 0; i < 64; i++) {
        const float t = i / 63.f;
        float v[3];
        for (int j = 0; j < 3; j++) { const float full = FUR[m][j] * (L.amb[j] + L.dif[j]); v[j] = t < .72f ? FUR[m][j] * mixf(L.amb[j] * .5f, L.amb[j] + L.dif[j], t / .72f) : mixf(MIN(255, full), L.rim[j], (t - .72f) / .28f * .75f); }
        fur[m << 6 | i] = rgb16(v[0], v[1], v[2]);
    }
    for (int k = 0; k < 3; k++) for (int i = 0; i <= COUNT[k]; i++) { ring_sin[k][i] = fsin(TAU * i / COUNT[k]); ring_cos[k][i] = fcos(TAU * i / COUNT[k]); }
}
static v3 turned(v3 p) // a direction
{
    const float y = p.y * C.ct + p.z * C.st, z = p.z * C.ct - p.y * C.st, x = p.x + C.lean * y;
    return V(x * C.cy + z * C.sy, y, z * C.cy - x * C.sy);
}
static v3 world(v3 p) { v3 q = turned(V(p.x, p.y - 28, p.z)); return V(C.at.x + q.x * C.s + C.lean * 28 * C.s * C.cy, C.at.y + (q.y + 28) * C.s, C.at.z + q.z * C.s); }
APP_HOT static vert_t vert(v3 p, v3 n)
{
    const v3 w = world(p), m = unit3(turned(n));
    const float nv = dot3(m, unit3(sub3(cam.c, w))), d = dot3(m, L.dir), e = 1 - clampf(nv, 0, 1);
    return (vert_t){ w, 63 * (.2f + .22f * (m.y * .5f + .5f) + .32f * MAX(0, d) + e * e * e * clampf(d + .4f, 0, 1) * .42f * L.rim_k), nv };
}
APP_HOT static void patch(ctx_t *g, int rings, int sides, int which)
{
    const coat_t *T = &coat[which];
    const float n = 1 << T->log2, du = n / sides, dv = n / (rings - 1);
    for (int i = 0; i < rings - 1; i++) for (int k = 0; k < sides; k++) {
        const vert_t *a = &grid[i][k], *b = a + 1, *d = &grid[i + 1][k], *c = d + 1;
        if (a->nv < -.1f && b->nv < -.1f && c->nv < -.1f && d->nv < -.1f) continue;
        const float u = k * du, v = i * dv, u2 = u + du - .02f, v2 = v + dv - .02f;
        const v3 p[4] = { a->p, b->p, c->p, d->p };
        const float at[12] = { u, v, a->b, u2, v, b->b, u2, v2, c->b, u, v2, d->b };
        shape_skin(g, p, at, 4, T, fur);
    }
}
static int coarser(int kind) { return kind && opt.size != SIZE_FULL && C.po->k != SIT ? kind - 1 : kind; }
static void ring(int row, v3 p, v3 t, float r, float off, float sc, float wide, int kind) // t: where the tube goes
{
    const v3 u = unit3(V(1 - t.x * t.x, -t.x * t.y, -t.x * t.z)), n = cross3(t, u);
    const v3 o = V(p.x + t.x * off * r, p.y + t.y * off * r, p.z + t.z * off * r);
    const int sides = COUNT[kind];
    for (int k = 0; k < sides; k++) {
        const float c = ring_cos[kind][k] * sc, s = ring_sin[kind][k] * sc, cw = c * wide * r, sr = s * r;
        grid[row][k] = vert(V(o.x + u.x * cw - n.x * sr, o.y + u.y * cw - n.y * sr, o.z + u.z * cw - n.z * sr), V(u.x * c - n.x * s + t.x * off * 1.4f, u.y * c - n.y * s + t.y * off * 1.4f, u.z * c - n.z * s + t.z * off * 1.4f));
    }
    grid[row][sides] = grid[row][0];
}
static float spline(float a, float b, float d, float e, float t) { return .5f * (2 * b + (d - a) * t + (2 * a - 5 * b + 4 * d - e) * t * t + (3 * b - a - 3 * d + e) * t * t * t); }
static void tube(ctx_t *g, const v3 *p, const float *r, int n, int per, int kind, int which, float wide) // through n points, each with a thickness
{
    v3 P[12];
    float w[12];
    if (coarser(kind) < kind) { kind--; per = (per + 1) / 2; }
    int m = 0;
    for (int i = 0; i < n - 1; i++) for (int k = 0; k < per + (i == n - 2); k++) {
        const v3 a = p[MAX(0, i - 1)], b = p[i], d = p[i + 1], e = p[MIN(n - 1, i + 2)];
        const float t = (float)k / per;
        P[m] = V(spline(a.x, b.x, d.x, e.x, t), spline(a.y, b.y, d.y, e.y, t), spline(a.z, b.z, d.z, e.z, t));
        w[m++] = mixf(r[i], r[i + 1], t);
    }
    int row = 0;
    v3 t = unit3(sub3(P[1], P[0]));
    ring(row++, P[0], t, w[0], -.62f, .12f, wide, kind); ring(row++, P[0], t, w[0], -.4f, .7f, wide, kind);
    for (int i = 0; i < m; i++) { t = unit3(sub3(P[MIN(m - 1, i + 1)], P[MAX(0, i - 1)])); ring(row++, P[i], t, w[i], 0, 1, wide, kind); }
    ring(row++, P[m - 1], t, w[m - 1], .4f, .7f, wide, kind); ring(row++, P[m - 1], t, w[m - 1], .62f, .12f, wide, kind);
    patch(g, row, COUNT[kind], which);
}
static struct { v3 o; float cn, sn, ct, st; } H; // how the head is held
static v3 held(v3 p)
{
    const float a = p.x - H.o.x, b = p.y - H.o.y, c = p.z - H.o.z, z = c * H.cn - b * H.sn;
    return V(H.o.x + a * H.ct + z * H.st, H.o.y + b * H.cn + c * H.sn, H.o.z + z * H.ct - a * H.st);
}
static v3 held_way(v3 n) { const float z = n.z * H.cn - n.y * H.sn; return V(n.x * H.ct + z * H.st, n.y * H.cn + n.z * H.sn, z * H.ct - n.x * H.st); }
static void ball(ctx_t *g, v3 o, v3 r, int rings, int kind, int which, bool head)
{
    if (coarser(kind) < kind) { kind--; rings = rings * 2 / 3; }
    const int sides = COUNT[kind];
    const v3 in = V(1 / r.x, 1 / r.y, 1 / r.z);
    for (int i = 0; i <= rings; i++) {
        const float a = clampf((float)i / rings, .02f, .98f) * TAU / 2, sa = fsin(a), ca = -fcos(a);
        for (int k = 0; k < sides; k++) {
            const v3 n = V(sa * ring_cos[kind][k], sa * ring_sin[kind][k], ca), p = V(o.x + n.x * r.x, o.y + n.y * r.y, o.z + n.z * r.z), w = V(n.x * in.x, n.y * in.y, n.z * in.z);
            grid[i][k] = head ? vert(held(p), held_way(w)) : vert(p, w);
        }
        grid[i][sides] = grid[i][0];
    }
    patch(g, rings + 1, sides, which);
}
static void face(ctx_t *g, const v3 *p, int n, const float col[3], v3 mid, int bias) // a flat piece of the head. mid: a point behind it
{
    v3 w[8];
    for (int i = 0; i < n; i++) w[i] = world(held(p[i]));
    v3 m = unit3(cross3(sub3(w[1], w[0]), sub3(w[2], w[0])));
    if (dot3(m, sub3(w[0], world(held(mid)))) < 0) m = V(-m.x, -m.y, -m.z);
    if (dot3(m, sub3(cam.c, w[0])) < 0) return;
    const float d = MAX(0, dot3(m, L.dir));
    shape_flat(g, w, n, rgb16(col[0] * (L.amb[0] + L.dif[0] * d), col[1] * (L.amb[1] + L.dif[1] * d), col[2] * (L.amb[2] + L.dif[2] * d)), bias);
}
static void disc(ctx_t *g, int s, float x, float y, float z, float rx, float ry, const float col[3], int bias)
{
    v3 p[8];
    for (int i = 0; i < 8; i++) { const float dx = fcos(i * TAU / 8) * rx; p[i] = V(H.o.x + s * (x + dx), H.o.y + y + fsin(i * TAU / 8) * ry, H.o.z + z - dx * .5f); }
    face(g, p, 8, col, H.o, bias);
}
static void head(ctx_t *g, v3 o, float turn, float nod)
{
    static const float INNER[3] = { 244, 164, 147 }, EYE[3] = { 216, 240, 90 }, LINE[3] = { 37, 17, 10 }, WHITE[3] = { 255, 255, 255 }, NOSE[3] = { 226, 104, 95 }, HAIR[3] = { 215, 218, 230 };
    H.o = o; H.cn = fcos(nod); H.sn = fsin(nod); H.ct = fcos(turn); H.st = fsin(turn);
    const bool front = C.po->k == SIT; // the face is only seen when it sits
    ball(g, o, V(15.5f, 13, 13), 9, 2, COAT_HEAD, true);
    for (int s = -1; s < 2; s += 2) {
        #define EAR_AT(a_, b_, c_) V(o.x + s * (a_), o.y + (b_), o.z + (c_))
        const v3 tip = EAR_AT(12, 25, 1), a = EAR_AT(3.2f, 11, 4), b = EAR_AT(14.6f, 6, 4), c = EAR_AT(9.5f, 9, -5), m = EAR_AT(9.4f, 12, 1);
        face(g, (v3[]){ a, b, tip }, 3, FUR[0], m, 0); face(g, (v3[]){ a, c, tip }, 3, FUR[0], m, 0); face(g, (v3[]){ b, c, tip }, 3, FUR[1], m, 0);
        if (!front) continue;
        static const float IN[3][3] = { { .7f, .16f, .14f }, { .16f, .7f, .14f }, { .12f, .14f, .74f } };
        v3 q[3];
        for (int i = 0; i < 3; i++) q[i] = V(a.x * IN[i][0] + b.x * IN[i][1] + tip.x * IN[i][2], a.y * IN[i][0] + b.y * IN[i][1] + tip.y * IN[i][2], a.z * IN[i][0] + b.z * IN[i][1] + tip.z * IN[i][2] + .5f);
        face(g, q, 3, INNER, m, 8);
        if (C.po->shut) disc(g, s, 6.2f, 1, 12, 3.6f, .7f, LINE, 60);
        else { disc(g, s, 6.2f, 1.4f, 11.9f, 3.9f, 4.3f, EYE, 50); disc(g, s, 6, 1.2f, 12.1f, 2.2f, 3.7f, LINE, 62); disc(g, s, 6.9f, 3, 12.3f, 1, 1.2f, WHITE, 74); }
        ball(g, EAR_AT(3.4f, -5.4f, 10.5f), V(4.6f, 3.8f, 4.4f), 4, 0, COAT_CREAM, true);
        for (int i = -1; i < 2; i++) face(g, (v3[]){ EAR_AT(5, -4.6f + i * .7f, 13.4f), EAR_AT(5, -5.2f + i * .7f, 13.4f), EAR_AT(23, -3.6f + i * 4.2f, 7) }, 3, HAIR, EAR_AT(5, -5, 8), 30);
    }
    if (front) face(g, (v3[]){ V(o.x - 2.4f, o.y - 1.4f, o.z + 14.6f), V(o.x + 2.4f, o.y - 1.4f, o.z + 14.6f), V(o.x, o.y - 4.2f, o.z + 15.6f) }, 3, NOSE, o, 80);
}
static void leg(ctx_t *g, float x, float hz, float hy, float fz, float fy, float bend, const float r[3])
{
    float dz = fz - hz, dy = fy - hy, l2 = dz * dz + dy * dy;
    if (l2 > 30.5f * 30.5f) { const float k = 30.5f * rsqrt(l2); dz *= k; dy *= k; l2 = 30.5f * 30.5f; }
    const float q = rsqrt(l2 + .01f), h2 = 15.5f * 15.5f - l2 * .25f, h = h2 > .01f ? h2 * rsqrt(h2) : 0;
    fz = hz + dz; fy = hy + dy;
    tube(g, (v3[]){ V(x * .8f, hy, hz), V(x, hy + dy / 2 + dz * q * h * bend, hz + dz / 2 - dy * q * h * bend), V(x, fy + 4, fz) }, r, 3, 2, 0, COAT_LIMB, 1);
    ball(g, V(x, fy + 3.2f, fz + 2), V(4.6f, 3.4f, 6), 3, 0, COAT_CREAM, false);
}
void cat_draw(ctx_t *g, const pose_t *po, v3 at, float yaw, float size)
{
    const float t = po->t;
    C.at = at; C.s = size / 58; C.cy = fcos(yaw); C.sy = fsin(yaw); C.ct = fcos(po->tilt); C.st = fsin(po->tilt); C.lean = po->lean; C.po = po;
    if (po->k == SIT) {
        const float w = fsin(t * 1.7f) * 5;
        tube(g, (v3[]){ V(0, 7, -16), V(16, 4, -20), V(27 + w * .3f, 4, -8), V(30 + w, 6 + fabs1(w) * .4f, 8) }, (float[]){ 5.4f, 5, 4.6f, 3.8f }, 4, 3, 0, COAT_TAIL, 1);
        tube(g, (v3[]){ V(0, 13, -8), V(0, 25, -5), V(0, 38, 3), V(0, 47, 8) }, (float[]){ 14.5f, 14, 11.5f, 9 }, 4, 3, 2, COAT_SIT, 1);
        ball(g, V(0, 30, 7), V(7.5f, 13, 8), 6, 1, COAT_CREAM, false);
        for (int s = -1; s < 2; s += 2) {
            ball(g, V(s * 11, 11, -3), V(8, 11.5f, 13), 6, 1, COAT_THIGH, false); ball(g, V(s * 12, 3.4f, 9), V(5, 3.6f, 7), 4, 0, COAT_CREAM, false);
            tube(g, (v3[]){ V(s * 5.4f, 28, 7), V(s * 6, 14, 10), V(s * 6, 4, 10) }, (float[]){ 6, 4.8f, 4.2f }, 3, 2, 0, COAT_LIMB, 1); ball(g, V(s * 6, 3.4f, 12), V(5, 3.6f, 6.4f), 4, 0, COAT_CREAM, false);
        }
        head(g, V(0, 57 + fsin(t * 1.7f) * .5f, 11), po->turn, 0);
        return;
    }
    const float a = po->p * TAU, c = fcos(a);
    float arch = 0, dy = 0, hy = 44, side = 1, nod = 0, f[4][2]; // feet: back left, front left, back right, front right; forward, up
    const float hz = 36;
    v3 tail[4];
    switch (po->k) {
    case RUNNING:
        arch = c * 4.5f; dy = c * 2.5f + 1; hy = 45 - c;
        for (int i = 0; i < 2; i++) { const float q = a + (i ? 0 : .13f * TAU), cs = fcos(q), sn = fsin(q); f[i * 2][0] = -19 - cs * 19; f[i * 2][1] = MAX(0, sn) * 13; f[i * 2 + 1][0] = 19 + cs * 19; f[i * 2 + 1][1] = MAX(0, -sn) * 13; }
        tail[0] = V(0, 31 + dy, -31); tail[1] = V(fsin(a) * 3, 37, -43); tail[2] = V(fsin(a - .15f * TAU) * 6, 49, -50); tail[3] = V(fsin(a - .3f * TAU) * 10, 63, -52);
        break;
    case UP: { static const float F[4][2] = { { -38, 2 }, { 32, 20 }, { -35, -1 }, { 35, 17 } }; for (int i = 0; i < 8; i++) f[i / 2][i & 1] = F[i / 2][i & 1]; hy = 46; tail[0] = V(0, 30, -31); tail[1] = V(2, 27, -44); tail[2] = V(4, 26, -56); tail[3] = V(6, 31, -67); break; }
    case DOWN: { static const float F[4][2] = { { -25, 8 }, { 33, 5 }, { -22, 6 }, { 36, 3 } }; for (int i = 0; i < 8; i++) f[i / 2][i & 1] = F[i / 2][i & 1]; arch = -3; hy = 43; tail[0] = V(0, 31, -31); tail[1] = V(3, 41, -41); tail[2] = V(5, 54, -45); tail[3] = V(6, 68, -45); break; }
    default: { static const float F[4][2] = { { -36, 0 }, { 40, 0 }, { -33, 0 }, { 44, 0 } }; for (int i = 0; i < 8; i++) f[i / 2][i & 1] = F[i / 2][i & 1]; dy = -15; hy = 23; side = 1.5f; nod = .15f; tail[0] = V(0, 15, -31); tail[1] = V(fsin(t * 20) * 3, 14, -44); tail[2] = V(fsin(t * 20 - 1) * 6, 18, -56); tail[3] = V(fsin(t * 20 - 2) * 9, 25, -66); }
    }
    static const float BACK[3] = { 9, 5, 3.6f }, FRONT[3] = { 6.6f, 4.6f, 3.6f };
    tube(g, tail, (float[]){ 5, 4.8f, 4.5f, 3.6f }, 4, 2, 0, COAT_TAIL, 1);
    leg(g, -8 * side, -20, 26 + dy, f[0][0], f[0][1], -1, BACK); leg(g, 8 * side, -20, 26 + dy, f[2][0], f[2][1], -1, BACK);
    tube(g, (v3[]){ V(0, 29 + dy, -25), V(0, 31 + arch * .8f + dy, -8), V(0, 30 + arch * .4f + dy, 11), V(0, 32 + dy, 23), V(0, hy - 5, hz - 6) }, (float[]){ 11.5f, 11.5f, 11.5f, 11, 9 }, 5, 2, 2, COAT_BODY, 1.02f);
    head(g, V(0, hy, hz), 0, nod);
    leg(g, -7 * side, 18, 25 + dy, f[1][0], f[1][1], 1, FRONT); leg(g, 7 * side, 18, 25 + dy, f[3][0], f[3][1], 1, FRONT);
}
