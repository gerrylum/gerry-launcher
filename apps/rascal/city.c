// The city around the cat, in three moods. Everything near is made of pictures on flat walls; the skyline is one picture far away.
#include "scene.h"
#include <string.h>
enum { T_BRICK, T_WALL, T_SLATE, T_METAL, T_GRAVEL, T_STONE, T_WOOD, TEXTURES };
enum { FRONT, SIDE, TOP };
#define CELL_W 1.75f // of the wall around one window, as painted
#define CELL_H 1.8f

typedef struct { uint8_t c[3]; } col_t;
#define H(x) { { 0x##x >> 16 & 255, 0x##x >> 8 & 255, 0x##x & 255 } }
typedef struct {
    const char *name;
    float wall_k, own, share_k; // how bright walls are, how strong the light of windows, bulbs and fish
    float light[3][3];          // front, side, top
    col_t haze, low, roof[3], edge, wall[3], side[4], brick, lip, clay, wood, post, cloth[4], fish, bird, bulb[3], dust, plain;
    float path[3];
    light_t cat;
} mood_t;
static const mood_t MOOD[MOODS] = {
    { "Moonlight", 2.1f, 1, 1, { { .62f, .62f, .7f }, { .82f, .82f, .9f }, { 1, 1, 1 } }, H(22366e), H(050919), { H(33457f), H(3d4078), H(2f4c7c) }, H(a9bfee), { H(432d40), H(252b52), H(3a2a46) }, { H(3c2b45), H(20294f), H(472e3c), H(2b2a50) }, H(8a5f8c), H(a9bfee), H(8a6a8e), H(a8835e), H(7387bd), { H(dfe8ff), H(8ba4e2), H(d2556a), H(f0ead6) }, H(8feaff), H(8ea5dc), { H(ff785a), H(ffcd60), H(78d2be) }, H(7f95cf), H(788cc8),
      { 60, 85, 150 }, { { -.252f, .756f, .605f }, { .72f, .66f, .74f }, { .5f, .5f, .5f }, { 219, 229, 255 }, .7f } },
    { "Morning", .95f, .62f, .2f, { { .8f, .84f, .9f }, { .92f, .93f, .95f }, { 1, 1, 1 } }, H(d3efe6), H(8fc0cc), { H(5b93b3), H(6c9aae), H(5a87ad) }, H(e6f4f2), { H(d98e6c), H(e2bf9a), H(c77f68) }, { H(d98a68), H(e6cba6), H(c4775f), H(d9b48e) }, H(c9735a), H(fff8e6), H(b5624a), H(c99b62), H(2d5a7b), { H(fffaf0), H(4a7fa6), H(f7f0dc), H(7fb5b5) }, H(1f6690), H(4c6f88), { H(fffaf0), H(2d5a7b), H(fffaf0) }, H(f4fbf8), H(ffffff),
      { 0, 0, 0 }, { { -.316f, .896f, .316f }, { .72f, .72f, .76f }, { .4f, .38f, .34f }, { 255, 246, 220 }, .45f } },
    { "Dusk", 1.7f, .95f, .8f, { { .66f, .6f, .74f }, { .86f, .82f, .9f }, { 1, 1, 1 } }, H(e8798f), H(4a2468), { H(7b4a9c), H(6a4fa6), H(8a4890) }, H(ffc9a0), { H(5a2f7c), H(4b3288), H(6c2f70) }, { H(7c3a5c), H(5b3280), H(8a4450), H(4b3a86) }, H(d9613f), H(ffe9c4), H(a83f4a), H(e0a066), H(e2a5b8), { H(5fd0c5), H(ff6f91), H(fff4dc), H(8f80f5) }, H(7ff5e2), H(c3b9ee), { H(ffe29a), H(7ff5e2), H(ff8fa8) }, H(ffd5c0), H(be96e6),
      { 150, 78, 58 }, { { .206f, .619f, .757f }, { .68f, .6f, .66f }, { .44f, .42f, .4f }, { 255, 224, 168 }, .7f } },
};
static tex_t tex[TEXTURES];
coat_t coat[COATS];
static struct { const uint8_t *img; const uint16_t *pal; int w, h; } sky[MOODS];
static struct { int w, h; const uint8_t *d; } logo;
static uint8_t pattern[16];
static APP_SLOW uint8_t spot[4096];
static APP_SLOW uint16_t ground[SCR_H];
static const mood_t *M;
static uint16_t *luts;
static int nluts;
static struct { mat_t wall[7][2], roof[3], deck[3], stone[3], lip[3], brick[2], wood[2], old; } mat; // wall: colour of the house, front or side
#define LUTS (7 * 2 + 6 + 6 + 5)

static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
bool scene_init(const uint8_t *bin, void *(*alloc)(size_t))
{
    if (memcmp(bin, "RSC1", 4) || u32(bin + 4) != TEXTURES || u32(bin + 8) != COATS) return false;
    for (int i = 0; i < 16; i++) pattern[i] = bin[12 + (i >> 2)] >> (i & 3) * 2 & 3;
    const uint8_t *h = bin + 16;
    for (int i = 0; i < TEXTURES; i++, h += 16) {
        const uint8_t *d = bin + u32(h);
        int n = u32(h + 4), log = 0;
        while (1 << log < n) log++;
        tex[i].pal = d; tex[i].log2 = log; tex[i].top = u32(h + 8) - 1; memcpy(&tex[i].per, h + 12, 4);
        d += 512;
        for (int l = 0; l <= tex[i].top; l++) { tex[i].lvl[l] = d; d += (n >> l) * (n >> l); }
    }
    for (int i = 0; i < COATS; i++, h += 16) { int n = u32(h + 4), log = 0; while (1 << log < n) log++; coat[i] = (coat_t){ bin + u32(h), log }; }
    for (int i = 0; i < MOODS; i++, h += 16) { const uint8_t *d = bin + u32(h); sky[i].pal = (const uint16_t *)d; sky[i].img = d + 512; sky[i].w = u32(h + 4); sky[i].h = u32(h + 8); }
    logo.w = u32(h + 4); logo.h = u32(h + 8); logo.d = bin + u32(h);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { const float a = (x - 31.5f) / 31.5f, b = (y - 31.5f) / 31.5f, q = a * a + b * b, r = q < 1e-4f ? 0 : q * rsqrt(q), k = MAX(0, 1 - r); spot[y << 6 | x] = (uint8_t)(k * k * 31.9f); }
    r3d_glow_picture(spot);
    luts = alloc(LUTS * 2048);
    return luts != 0;
}
const uint16_t *scene_logo(int *w, int *h, const uint8_t **a) { *w = logo.w; *h = logo.h; *a = logo.d + logo.w * logo.h * 2; return (const uint16_t *)logo.d; }
const char *scene_name(int m) { return MOOD[m].name; }

static mat_t made(int t, const col_t *c, float k, int light) // a picture in the colour c and the light of one direction, for 16 steps of haze
{
    uint16_t *lut = luts + nluts++ * 1024;
    const uint8_t *p = tex[t].pal;
    for (int i = 0; i < 64; i++, p += 8) {
        float v[3], own[3];
        for (int j = 0; j < 3; j++) { const float tint = mixf(c->c[j] * k, M->plain.c[j], p[6] / 255.f); v[j] = MIN(255, p[j] * tint * (1 / 200.f) * M->light[light][j]); own[j] = p[3 + j] * M->own; }
        const float glow = MIN(1, MAX(own[0], own[1]) / 160);
        for (int l = 0; l < 16; l++) { const float f = l / 15.5f * (1 - .35f * glow); lut[l << 6 | i] = rgb16(mixf(MIN(255, v[0] + own[0]), M->haze.c[0], f), mixf(MIN(255, v[1] + own[1]), M->haze.c[1], f), mixf(MIN(255, v[2] + own[2]), M->haze.c[2], f)); }
    }
    return (mat_t){ &tex[t], lut };
}
static int mood;
void scene_mood(int m)
{
    mood = m; M = &MOOD[m]; nluts = 0;
    memcpy(fog_rgb, M->haze.c, 3);
    cat_colours(&M->cat);
    for (int h = 0; h < 7; h++) for (int l = 0; l < 2; l++) mat.wall[h][l] = made(T_WALL, h < 4 ? &M->side[h] : &M->wall[h - 4], M->wall_k, l);
    for (int i = 0; i < 3; i++) { mat.roof[i] = made(T_SLATE + i, &M->roof[i], 1.15f, TOP); mat.deck[i] = made(T_SLATE + i, &M->roof[i], 1.25f, TOP); }
    for (int l = 0; l < 3; l++) { mat.stone[l] = made(T_STONE, &M->edge, l == TOP ? 1 : .75f, l); mat.lip[l] = made(T_STONE, &M->lip, 1, l); }
    for (int l = 0; l < 2; l++) mat.brick[l] = made(T_BRICK, &M->brick, 1.15f, l);
    mat.old = made(T_WOOD, &M->wood, .62f, TOP);
    mat.wood[0] = made(T_WOOD, &M->wood, 1.2f, TOP); mat.wood[1] = made(T_WOOD, &M->wood, 1.05f, SIDE);
    for (int y = 0; y < SCR_H; y++) { const float f = clampf((y - 200) / 248.f, 0, 1); ground[y] = rgb16(mixf(M->haze.c[0], M->low.c[0], f), mixf(M->haze.c[1], M->low.c[1], f), mixf(M->haze.c[2], M->low.c[2], f)); }
}

/* ---------- building blocks ---------- */
static const float ONE[3] = { 1, 1, 1 };
static uint16_t tone(const col_t *c, float k, const float *l, float z)
{
    const float f = haze(z - cam.c.z);
    return rgb16(mixf(MIN(255, c->c[0] * k * l[0]), fog_rgb[0], f), mixf(MIN(255, c->c[1] * k * l[1]), fog_rgb[1], f), mixf(MIN(255, c->c[2] * k * l[2]), fog_rgb[2], f));
}
static void flat(ctx_t *g, const v3 *p, int n, const col_t *c, float k, const float *l, int bias) { shape_flat(g, p, n, tone(c, k, l, p[0].z), bias); }
typedef struct { float x0, x1, y0, y1, z0, z1; } box_t;
enum { B_FRONT = 1, B_TOP = 2, B_SIDES = 4, B_ALL = 7 };
static void box(ctx_t *g, box_t b, const mat_t m[3], const col_t *c, float k, int parts, int bias) // with a picture for each direction, or one colour
{
    const v3 e = cam.c;
    if (b.z1 < e.z + .5f) return;
    float uv[8];
    #define UV(a0, a1, b0, b1, t) do { const float q = (t)->per; const float w[8] = { (a0) * q, (b0) * q, (a1) * q, (b0) * q, (a1) * q, (b1) * q, (a0) * q, (b1) * q }; memcpy(uv, w, sizeof uv); } while (0)
    if (parts & B_FRONT && e.z < b.z0) {
        const v3 p[4] = { V(b.x0, b.y0, b.z0), V(b.x1, b.y0, b.z0), V(b.x1, b.y1, b.z0), V(b.x0, b.y1, b.z0) };
        if (m) { UV(b.x0, b.x1, -b.y0, -b.y1, m[FRONT].t); shape_tex(g, p, uv, 4, &m[FRONT], bias); } else flat(g, p, 4, c, k, M->light[FRONT], bias);
    }
    if (parts & B_TOP && e.y > b.y1) {
        const v3 p[4] = { V(b.x0, b.y1, b.z0), V(b.x1, b.y1, b.z0), V(b.x1, b.y1, b.z1), V(b.x0, b.y1, b.z1) };
        if (m) { const float o = (float)ifloor(b.z0); UV(b.x0, b.x1, -(b.z0 - o), -(b.z1 - o), m[TOP].t); shape_tex(g, p, uv, 4, &m[TOP], bias); } else flat(g, p, 4, c, k, M->light[TOP], bias);
    }
    if (parts & B_SIDES && (e.x < b.x0 || e.x > b.x1)) {
        const float x = e.x < b.x0 ? b.x0 : b.x1;
        const v3 p[4] = { V(x, b.y0, b.z0), V(x, b.y0, b.z1), V(x, b.y1, b.z1), V(x, b.y1, b.z0) };
        if (m) { UV(0, b.z1 - b.z0, -b.y0, -b.y1, m[SIDE].t); shape_tex(g, p, uv, 4, &m[SIDE], bias); } else flat(g, p, 4, c, k, M->light[SIDE], bias);
    }
}
#define BOX(...) ((box_t){ __VA_ARGS__ })
static APP_SLOW float round_x[11], round_z[11];
static void prism(ctx_t *g, float x, float z, float r, float y0, float y1, const mat_t *m, const col_t *c, float r1) // ten sides, r1 0 is a cone
{
    for (int i = 5; i < 10; i++) { // the half that faces the camera
        const float a = round_x[i] * r, b = round_x[i + 1] * r, d = round_z[i] * r, e = round_z[i + 1] * r, k = r1 / r, shade = .74f + .05f * (i < 7 ? 9 - i : i - 5);
        const v3 p[4] = { V(x + a, y0, z + d), V(x + b, y0, z + e), V(x + b * k, y1, z + e * k), V(x + a * k, y1, z + d * k) };
        if (m) { const float q = m->t->per, uv[8] = { i * 12.8f, -y0 * q, i * 12.8f + 12.7f, -y0 * q, i * 12.8f + 12.7f, -y1 * q, i * 12.8f, -y1 * q }; shape_tex(g, p, uv, 4, m, 0); }
        else flat(g, p, r1 > 0 ? 4 : 3, c, shade, M->light[SIDE], 0);
    }
}
static void glow(ctx_t *g, const v3 p[4], float r, float gr, float b, float k, int bias) { const float c[3] = { r * k, gr * k, b * k }; if (k > .02f) shape_glow(g, p, c, bias); }
static void halo(ctx_t *g, v3 o, float s, const col_t *c, float k) { const v3 p[4] = { V(o.x - s, o.y - s, o.z), V(o.x + s, o.y - s, o.z), V(o.x + s, o.y + s, o.z), V(o.x - s, o.y + s, o.z) }; glow(g, p, c->c[0], c->c[1], c->c[2], k * M->share_k, 40); }

/* ---------- things ---------- */
static struct { v3 at; float yaw, size; pose_t pose; bool rest; float floor; bool shadow; int deck; } hero;
static int window_at(uint32_t s, int i, int j) { return pattern[((j + (s >> 3)) & 3) << 2 | ((i + s) & 3)]; }
static int windows(float w) { const int n = (int)(w / CELL_W + .5f); return n < 1 ? 1 : n; } // in a row: a whole number, a little wider or narrower than painted
static void wall(ctx_t *g, const mat_t *m, uint32_t s, v3 a, float dx, float dz, float w, float y1, float y0) // from a corner along x or z
{
    const float u0 = (s & 3) * 128, u1 = u0 + windows(w) * 128, v0 = (s >> 3 & 3) * 128, v1 = v0 + (y1 - y0) * (128 / CELL_H);
    if (y0 < y1) shape_tex(g, (v3[]){ V(a.x, y0, a.z), V(a.x + dx * w, y0, a.z + dz * w), V(a.x + dx * w, y1, a.z + dz * w), V(a.x, y1, a.z) }, (float[]){ u0, v1, u1, v1, u1, v0, u0, v0 }, 4, m, 0);
}
static float hidden_below(float x, float z0, float z1) // how much of a wall at x cannot be seen past the edge of the roof the cat is on
{
    const float edge = (x > 0 ? 1 : -1) * (ROOF_W + .1f), part = (edge - cam.c.x) / (x - cam.c.x);
    const roof_t *r = game_roof(cam.c.z + (z0 - cam.c.z) * part), *q = game_roof(cam.c.z + (z1 - cam.c.z) * part);
    if (!r || r != q || cam.c.y < r->y + .3f) return -8;
    return MAX(-8, r->y + .26f - (cam.c.y - r->y - .26f) / part * (1 - part) - .15f);
}
static void house(ctx_t *g, const house_t *b, int right)
{
    const float d = b->z0 - cam.c.z, sg = right ? 1 : -1, a = sg * b->d, o = sg * (b->d + 5.5f), x0 = MIN(a, o), x1 = MAX(a, o);
    if (b->z1 < cam.c.z + .5f || d > 58) return;
    const mat_t *m = mat.wall[b->s % 4];
    wall(g, &m[SIDE], b->s, V(a, 0, b->z0), 0, 1, b->z1 - b->z0, b->h, hidden_below(a, MAX(b->z0, cam.c.z), b->z1));
    if (d > .5f) wall(g, &m[FRONT], b->s + 5, V(x0, 0, b->z0), 1, 0, 5.5f, b->h, hidden_below(o, b->z0, b->z0));
    const mat_t st[3] = { mat.stone[FRONT], mat.stone[SIDE], mat.roof[b->s % 3] };
    box(g, BOX(x0 - .12f, x1 + .12f, b->h, b->h + .22f, b->z0 - .1f, b->z1), st, 0, 0, B_ALL, 3);
    const float tx = a + sg * 1.5f, tz = b->z0 + 2.2f;
    if (tz < cam.c.z + 1.5f) return;
    if (b->top < .4f && b->h < 4.5f) {
        for (int i = 0; i < 4; i++) { const float p = i & 1 ? .5f : -.5f, q = i & 2 ? .5f : -.5f; box(g, BOX(tx + p - .06f, tx + p + .06f, b->h, b->h + 1.1f, tz + q - .06f, tz + q + .06f), 0, &M->post, 1, B_FRONT, 0); }
        prism(g, tx, tz, .82f, b->h + 1.1f, b->h + 2.5f, &mat.wood[1], 0, .82f); prism(g, tx, tz, .95f, b->h + 2.5f, b->h + 3.2f, 0, &M->brick, 0);
    } else if (b->top < .75f) {
        const mat_t br[3] = { mat.brick[0], mat.brick[1], mat.lip[TOP] };
        box(g, BOX(tx - .5f, tx + .5f, b->h, b->h + 1.2f, tz, tz + .8f), br, 0, 0, B_FRONT | B_SIDES, 0); box(g, BOX(tx - .6f, tx + .6f, b->h + 1.2f, b->h + 1.36f, tz - .1f, tz + .9f), mat.lip, 0, 0, B_ALL, 0);
        for (int i = -1; i < 2; i += 2) box(g, BOX(tx + i * .25f - .13f, tx + i * .25f + .13f, b->h + 1.36f, b->h + 1.8f, tz + .27f, tz + .53f), 0, &M->clay, 1, B_FRONT | B_SIDES, 0);
    }
}
static void washing(ctx_t *g, const row_t *o, float y)
{
    uint32_t r = o->s;
    for (int i = -1; i < 2; i += 2) { const float x = i * 2.15f; box(g, BOX(x - .05f, x + .05f, y, y + 2.35f, o->z - .05f, o->z + .05f), 0, &M->post, 1, B_FRONT | B_SIDES, 0); box(g, BOX(x - .25f, x + .25f, y + 2.2f, y + 2.28f, o->z - .05f, o->z + .05f), 0, &M->post, 1, B_FRONT, 0); }
    box(g, BOX(-2.15f, 2.15f, y + 2.14f, y + 2.17f, o->z - .01f, o->z + .01f), 0, &M->lip, 1, B_FRONT, 0);
    int i = (int)(rnd1(&r) * 4);
    for (float x = -1.98f; x < 1.5f;) {
        const bool shirt = rnd1(&r) < .45f;
        const float w = shirt ? .95f : .8f + rnd1(&r) * .25f, s = fsin(G.t * 3 + x * 2 + (o->s & 63)) * .1f, t = y + 2.15f, z = o->z, h = y + .92f + rnd1(&r) * .1f;
        const col_t *c = &M->cloth[i++ & 3];
        const float *l = M->light[SIDE];
        if (x + w > 2.05f) break;
        if (shirt) {
            flat(g, (v3[]){ V(x + .22f, t, z), V(x + w - .22f, t, z), V(x + w - .2f + s, h, z - s), V(x + .2f + s, h, z - s) }, 4, c, 1, l, 0);
            flat(g, (v3[]){ V(x + .24f, t, z), V(x + .24f, t - .42f, z), V(x + .1f, t - .5f, z), V(x - .02f, t - .24f, z) }, 4, c, .9f, l, 0);
            flat(g, (v3[]){ V(x + w - .24f, t, z), V(x + w - .24f, t - .42f, z), V(x + w - .1f, t - .5f, z), V(x + w + .02f, t - .24f, z) }, 4, c, .9f, l, 0);
        } else {
            flat(g, (v3[]){ V(x, t, z), V(x + w, t, z), V(x + w + s, h, z - s), V(x + s, h, z - s) }, 4, c, 1, l, 0);
            flat(g, (v3[]){ V(x + s, h + .2f, z - s * .85f), V(x + w + s, h + .2f, z - s * .85f), V(x + w + s, h + .28f, z - s * .8f), V(x + s, h + .28f, z - s * .8f) }, 4, c, .72f, l, 12);
        }
        x += w + .12f;
    }
}
static void obstacle(ctx_t *g, int k, float x, float y, float z)
{
    const mat_t br[3] = { mat.brick[0], mat.brick[1], mat.lip[TOP] };
    if (k == POT) { box(g, BOX(x - .46f, x + .46f, y, y + .56f, z - .3f, z + .3f), br, 0, 0, B_FRONT | B_SIDES, 0); box(g, BOX(x - .54f, x + .54f, y + .56f, y + .68f, z - .38f, z + .38f), mat.lip, 0, 0, B_ALL, 0); return; }
    if ((int)(z * 7) % 3 == 0) {
        for (int i = 0; i < 4; i++) { const float p = i & 1 ? .36f : -.36f, q = i & 2 ? .3f : -.3f; box(g, BOX(x + p - .05f, x + p + .05f, y, y + .6f, z + q - .05f, z + q + .05f), 0, &M->post, 1, B_FRONT, 0); }
        prism(g, x, z, .56f, y + .6f, y + 1.8f, &mat.wood[1], 0, .56f); prism(g, x, z, .66f, y + 1.8f, y + 2.4f, 0, &M->brick, 0);
        return;
    }
    box(g, BOX(x - .5f, x + .5f, y, y + 1.75f, z - .35f, z + .35f), br, 0, 0, B_FRONT | B_SIDES, 0); box(g, BOX(x - .6f, x + .6f, y + 1.75f, y + 1.92f, z - .45f, z + .45f), mat.lip, 0, 0, B_ALL, 0);
    for (int i = -1; i < 2; i += 2) box(g, BOX(x + i * .26f - .15f, x + i * .26f + .15f, y + 1.92f, y + 2.35f, z - .15f, z + .15f), 0, &M->clay, 1, B_FRONT | B_SIDES, 0);
}
static void fish(ctx_t *g, const thing_t *f)
{
    const float y = f->y + fsin(G.t * 4 + f->z) * .05f, a = G.t * 2.4f + f->z * .5f, c = fcos(a) * 1.15f, d = fsin(a) * 1.15f, away = f->z - cam.c.z;
    #define P(l, h, w) V(f->x + (l) * c + (w) * d, y + (h) * 1.15f, f->z + (l) * d - (w) * c)
    const v3 N = P(.3f, 0, 0), T = P(-.2f, 0, 0), U = P(.04f, .15f, 0), D = P(.04f, -.15f, 0), t = P(-.16f, 0, 0), u = P(-.36f, .15f, 0), v = P(-.29f, 0, 0), w = P(-.36f, -.15f, 0);
    const float s = (cam.c.x - f->x) * d - (cam.c.z - f->z) * c > 0 ? .09f : -.09f; // the side that is seen
    const v3 L = P(.05f, 0, s);
    if (away > 16) { flat(g, (v3[]){ N, U, T, D }, 4, &M->fish, 1, ONE, 0); flat(g, (v3[]){ t, u, w }, 3, &M->fish, .8f, ONE, 0); return; }
    flat(g, (v3[]){ N, U, L }, 3, &M->fish, 1.1f, ONE, 0); flat(g, (v3[]){ N, D, L }, 3, &M->fish, .8f, ONE, 0); flat(g, (v3[]){ T, U, L }, 3, &M->fish, .95f, ONE, 0); flat(g, (v3[]){ T, D, L }, 3, &M->fish, .7f, ONE, 0);
    flat(g, (v3[]){ t, u, v }, 3, &M->fish, .85f, ONE, 0); flat(g, (v3[]){ t, w, v }, 3, &M->fish, .7f, ONE, 0);
    halo(g, V(f->x, f->y, f->z), .6f, &M->fish, .3f);
}
static void pigeon(ctx_t *g, float x, float y, float z, float flap, bool flying)
{
    #define Q(a, b, c) V(x + (a) * 1.45f, y + (b) * 1.45f, z + (c) * 1.45f)
    const v3 B[4] = { Q(0, .24f, .02f), Q(.11f, .15f, 0), Q(0, .05f, 0), Q(-.11f, .15f, 0) };
    static const float K[4] = { .8f, .62f, .62f, .9f };
    for (int i = 0; i < 4; i++) flat(g, (v3[]){ B[i], B[(i + 1) & 3], Q(0, .18f, -.26f) }, 3, &M->bird, K[i], ONE, 0);
    box(g, BOX(x - .08f, x + .08f, y + .32f, y + .5f, z + .14f, z + .32f), 0, &M->bird, .9f, B_FRONT | B_TOP, 0);
    if (flying) for (int s = -1; s < 2; s += 2) flat(g, (v3[]){ Q(0, .2f, .13f), Q(0, .2f, -.13f), Q(s * .26f, .2f + flap * .17f, -.14f), Q(s * .33f, .2f + flap * .2f, .03f) }, 4, &M->bird, s < 0 ? 1.1f : .95f, ONE, 0);
}
static void board(ctx_t *g, const mat_t *m, float x, float z0, float z1, float y0, float y1) // a plank
{
    const float a = MAX(z0, cam.c.z + .4f), y = mixf(y0, y1, (a - z0) / (z1 - z0)) + .06f, q = m->t->per;
    if (a < z1) shape_tex(g, (v3[]){ V(x - .5f, y, a), V(x + .5f, y, a), V(x + .5f, y1 + .06f, z1), V(x - .5f, y1 + .06f, z1) }, (float[]){ 0, 0, 63.9f, 0, 63.9f, (z1 - a) * q, 0, (z1 - a) * q }, 4, m, 6);
}
static void deck(ctx_t *g, const roof_t *b) // one roof to run on, and what stands on it
{
    const float cz = cam.c.z, ez = b->z + b->l, y = b->y, far = cz + 58;
    const bool calm = hero.rest;
    #define CLEAR(q) (!(calm && fabs1((q) - hero.at.z) < 5))
    if (b->z > far) return;
    const int kind = b->s % 3;
    for (int i = 0; i < b->nrows; i++) {
        const row_t *o = &b->row[i];
        if (o->z < (o->wash ? hero.at.z - .5f : cz + 2) || o->z > far || !CLEAR(o->z)) continue;
        if (o->wash) washing(g, o, y); else for (int l = 0; l < 3; l++) if (o->k[l]) obstacle(g, o->k[l], lane_x(l), y, o->z);
    }
    for (int i = 0; i < b->nfish; i++) if (!b->fish[i].gone && b->fish[i].z > cz + 2.5f && b->fish[i].z < cz + 40 && CLEAR(b->fish[i].z)) fish(g, &b->fish[i]);
    for (int i = 0; i < b->nbirds; i++) if (!b->bird[i].gone && b->bird[i].z > cz + 1 && b->bird[i].z < cz + 40 && CLEAR(b->bird[i].z)) pigeon(g, b->bird[i].x, b->bird[i].y, b->bird[i].z, 0, false);
    if (b->plank && b->pz1 > cz + .5f) {
        board(g, &mat.wood[0], lane_x(b->plank_lane), b->pz0, b->pz1, b->pya, b->pyb);
        const float x = lane_x(b->crack_lane), t = MAX(0, b->broke), drop = .3f + t * 5, fall = t * t * 9, m = mixf(b->pz0, b->pz1, .42f), my = mixf(b->pya, b->pyb, .42f) - drop - fall; // it hangs through where it is broken, and gives way there
        board(g, &mat.old, x, b->pz0, m - .35f, b->pya - fall, my); board(g, &mat.old, x, m + .35f, b->pz1, my, b->pyb - fall);
        #define AT(dx, a) V(x + (dx), mixf(b->pya - fall, my, (a) / (m - .35f - b->pz0)) + .08f, b->pz0 + (a))
        static const float ZIG[6][2] = { { -.12f, .5f }, { .16f, 1.3f }, { -.2f, 2 }, { .14f, 2.9f }, { -.1f, 3.7f }, { .06f, 4.6f } };
        if (b->pz0 > cz) for (int i = 0; i < 5; i++) {
            const float *p = ZIG[i], *q = ZIG[i + 1], w = .1f - i * .008f;
            flat(g, (v3[]){ AT(p[0] - w, p[1]), AT(p[0] + w, p[1]), AT(q[0] + w, q[1]), AT(q[0] - w, q[1]) }, 4, &M->wood, .06f, ONE, 9);
            const float s = i & 1 ? 1 : -1;
            flat(g, (v3[]){ AT(p[0], p[1] - .12f), AT(s * .5f, p[1] - .3f), AT(p[0], p[1] + .16f) }, 3, &M->wood, .06f, ONE, 9);
        }
    }
    if (ez < cz + .5f) return;
    if (b->ramp >= 0 && ez < far) { // boards that rise to the edge, with arrows on them
        const float x = lane_x(b->ramp), z = MAX(ez - RAMP_L, cz + .5f), q = mat.wood[0].t->per, up = RAMP_H / RAMP_L, lo = y + .02f + (z - ez + RAMP_L) * up, hi = y + .02f + RAMP_H;
        for (int s = -1; s < 2; s += 2) flat(g, (v3[]){ V(x + s * .6f, lo, z), V(x + s * .6f, y, z), V(x + s * .6f, y, ez), V(x + s * .6f, hi, ez) }, 4, &M->wood, .55f, ONE, 5);
        shape_tex(g, (v3[]){ V(x - .6f, lo, z), V(x + .6f, lo, z), V(x + .6f, hi, ez), V(x - .6f, hi, ez) }, (float[]){ 0, 0, 63.9f, 0, 63.9f, (ez - z) * q, 0, (ez - z) * q }, 4, &mat.wood[0], 6);
        #define ON(dx, a) V(x + (dx), y + .04f + (a) * up, ez - RAMP_L + (a))
        for (float a = .25f; a < 2; a += .75f) if (ez - RAMP_L + a > cz + .5f) for (int s = -1; s < 2; s += 2) flat(g, (v3[]){ ON(0, a + .4f), ON(s * .42f, a), ON(s * .42f, a + .25f), ON(0, a + .65f) }, 4, &M->bulb[0], 1, ONE, 9);
    }
    for (int s = -1; s < 2; s += 2) { // low walls along both edges
        const float x = s * ROOF_W;
        box(g, BOX(x - .1f, x + .1f, y - .1f, y + .26f, b->z, ez), mat.stone, 0, 0, B_ALL, 2);
    }
    const float q = tex[T_SLATE + kind].per, from = MAX(b->z, cz + .5f), o = from - b->z, u = ROOF_W * q; // only what is in front of the camera, so that the numbers stay small
    shape_tex(g, (v3[]){ V(-ROOF_W, y, from), V(ROOF_W, y, from), V(ROOF_W, y, ez), V(-ROOF_W, y, ez) }, (float[]){ -u, -o * q, u, -o * q, u, -b->l * q, -u, -b->l * q }, 4, &mat.deck[kind], 0);
    if (b->z > cz + .5f) {
        const int n = b->z - b->from > 11 ? 8 : 4; // storeys: more of them show across a long gap
        const float t = y - .1f, e = t - n * CELL_H, u0 = (b->s & 3) * 128, v0 = (b->s >> 3 & 3) * 128; // three windows wide
        box(g, BOX(-ROOF_W - .1f, ROOF_W + .1f, y - .28f, y + .02f, b->z - .1f, b->z + .18f), mat.stone, 0, 0, B_ALL, 3);
        shape_tex(g, (v3[]){ V(-ROOF_W, e, b->z), V(ROOF_W, e, b->z), V(ROOF_W, t, b->z), V(-ROOF_W, t, b->z) }, (float[]){ u0, v0 + n * 128, u0 + 384, v0 + n * 128, u0 + 384, v0, u0, v0 }, 4, &mat.wall[4 + kind][FRONT], 0);
    }
    flat(g, (v3[]){ V(-ROOF_W, y, ez - .22f), V(ROOF_W, y, ez - .22f), V(ROOF_W, y, ez), V(-ROOF_W, y, ez) }, 4, &M->edge, 1, M->light[TOP], 4);
    for (float z = b->z + 1.5f * (int)((MAX(b->z, cz + 1) - b->z) / 1.5f); z < MIN(ez - .8f, cz + 20); z += 1.5f) if (z > cz + .5f) for (int s = -1; s < 2; s += 2) flat(g, (v3[]){ V(s * .65f - .02f, y, z), V(s * .65f + .02f, y, z), V(s * .65f + .02f, y, z + .75f), V(s * .65f - .02f, y, z + .75f) }, 4, &M->edge, .72f, M->light[TOP], 3);
}
static void light_on_roof(ctx_t *g) // what falls out of the windows next to the roof, and the shine of the moon
{
    int n = 0;
    for (int k = 0; k < 2; k++) for (int i = 0; i < G.nside[k]; i++) {
        const house_t *b = &G.side[k][i];
        const float sg = k ? 1 : -1;
        if (b->z1 < cam.c.z + 1 || b->z0 > cam.c.z + 22) continue;
        const int nx = windows(b->z1 - b->z0);
        const float cell = (b->z1 - b->z0) / nx;
        for (int j = 0; j < nx; j++) {
            const float z = b->z0 + (j + .5f) * cell, away = z - cam.c.z;
            if (away < 1.5f || away > 20) continue;
            const roof_t *r = game_roof(z);
            if (!r || z - 1.4f < r->z || z + 1.4f > r->z + r->l || b->h < r->y + .4f) continue;
            const int row = (int)((b->h - r->y - .6f) / CELL_H); // the window that is just above the roof
            if (row < 0 || !window_at(b->s, j, row) || ++n > 8) continue;
            const float x1 = sg * 2.25f, x0 = sg * .45f, y = r->y;
            glow(g, (v3[]){ V(x0, y, z - 1.4f), V(x1, y, z - 1.4f), V(x1, y, z + 1.4f), V(x0, y, z + 1.4f) }, 200, 120, 56, .62f * M->share_k * (1 - away / 24), 5);
        }
    }
    const roof_t *r = game_roof(hero.at.z);
    if (r && M->path[0] > 0) { const float y = r->y, a = hero.at.z + 3, b = MIN(r->z + r->l, hero.at.z + 34); if (b > a + 2) glow(g, (v3[]){ V(-1.5f, y, a), V(1.5f, y, a), V(1.1f, y, b), V(-1.1f, y, b) }, M->path[0], M->path[1], M->path[2], 1, 5); }
}
static void lights(ctx_t *g)
{
    for (int k = 0; k < G.nstrings; k++) {
        const string_t *s = &G.string[k];
        const float away = s->z - cam.c.z;
        if (away < 1.5f || away > 45) continue;
        v3 a = V(0, 0, 0);
        for (int i = 0; i <= 11; i++) {
            const float t = i / 11.f;
            const v3 b = V(-4.1f + 8.2f * t, mixf(s->a, s->b, t) - fsin(t * TAU / 2) * .75f, s->z);
            if (i) {
                flat(g, (v3[]){ a, b, V(b.x, b.y + .03f, b.z), V(a.x, a.y + .03f, a.z) }, 4, &M->post, .7f, ONE, 0);
                if (i < 11) { const col_t *c = &M->bulb[i % 3]; flat(g, (v3[]){ V(b.x, b.y - .16f, b.z), V(b.x + .06f, b.y - .08f, b.z), b, V(b.x - .06f, b.y - .08f, b.z) }, 4, c, 1, ONE, 2); if (away < 20) halo(g, V(b.x, b.y - .08f, b.z), .42f, c, .55f); }
            }
            a = b;
        }
    }
    for (int i = 0; i < G.nbits; i++) {
        const bit_t *b = &G.bit[i];
        if (b->z < cam.c.z + 1) continue;
        if (b->k == BIRD) { pigeon(g, b->x, b->y, b->z, fsin(b->a * 26), true); continue; }
        const float s = b->k == SPARK ? .07f * (1 - b->a) : .05f + b->a * .12f;
        flat(g, (v3[]){ V(b->x - s, b->y, b->z), V(b->x, b->y - s, b->z), V(b->x + s, b->y, b->z), V(b->x, b->y + s, b->z) }, 4, b->k == SPARK ? &M->fish : &M->dust, 1, ONE, 0);
    }
}
static void the_cat(ctx_t *g)
{
    if (hero.shadow) {
        const float k = clampf(1 - (hero.at.y - hero.floor) / 3, .4f, 1) * (hero.rest ? 1.25f : 1);
        v3 p[8];
        for (int i = 0; i < 8; i++) p[i] = V(hero.at.x + fcos(i * TAU / 8) * .32f * k, hero.floor + .012f, hero.at.z - .05f + fsin(i * TAU / 8) * (hero.rest ? .34f : .66f) * k);
        flat(g, p, 8, &M->roof[hero.deck], .5f, M->light[TOP], 6);
    }
    cat_draw(g, &hero.pose, hero.at, hero.yaw, hero.size);
}
static struct { uint8_t kind, i; } todo[2 + ROOFS + 2 * SIDES_N];
enum { DO_CAT, DO_DECK, DO_LEFT, DO_RIGHT, DO_LIGHTS, DO_POOLS };
static void job(ctx_t *g, int i)
{
    switch (todo[i].kind) {
    case DO_CAT: the_cat(g); break;
    case DO_DECK: deck(g, &G.roof[todo[i].i]); break;
    case DO_LEFT: house(g, &G.side[0][todo[i].i], 0); break;
    case DO_RIGHT: house(g, &G.side[1][todo[i].i], 1); break;
    case DO_LIGHTS: lights(g); break;
    default: light_on_roof(g);
    }
}
void scene_draw(void)
{
    if (!round_x[0]) for (int i = 0; i < 11; i++) { round_x[i] = fcos(i * TAU / 10); round_z[i] = fsin(i * TAU / 10); }
    const bool rest = G.state == TITLE || G.state == OVER;
    v3 at = V(G.x, G.y, G.z);
    if (rest) {
        const roof_t *b = game_roof(at.z);
        for (int i = 0; (!b || at.z > b->z + b->l - 2.5f) && i < G.nroofs; i++) if (G.roof[i].z > at.z - 1) { b = &G.roof[i]; at.z = b->z + 2.5f; }
        at.x = 0; at.y = b ? b->y : 0;
    }
    const roof_t *now = game_roof(at.z);
    for (int i = 0; !now && i < G.nroofs; i++) if (G.roof[i].z > at.z) now = &G.roof[i];
    if (!now) now = &G.roof[0];
    static float was;
    const float aim = rest ? at.y : mixf(now->y, G.y, G.soar ? .75f : .35f), dt = clampf(G.t - was, 0, 1);
    was = G.t;
    if (G.fresh) { G.fresh = false; G.cam_y = aim; } else G.cam_y += (aim - G.cam_y) * MIN(1, dt * 7);
    float e = rest ? 0 : clampf(G.t / .7f, 0, 1);
    e = e * e * (3 - 2 * e);
    const float pitch = mixf(.09f, .185f, e);
    r3d_camera(V(at.x * .8f, G.cam_y + mixf(1.75f, G.slide > 0 ? 2.5f : 2.75f, e), at.z - mixf(3.4f, 5.1f, e)), pitch, rest ? 0 : clampf(-G.vx * .004f, -.03f, .03f) * e);
    const int ox = (int)(30 + cam.c.x * 7), most = sky[mood].w - SCR_W;
    r3d_sky(sky[mood].img, sky[mood].pal, sky[mood].w, sky[mood].h, ox < 0 ? 0 : ox > most ? most : ox, (int)((.1871f - pitch) * 386), ground);

    hero.at = at; hero.rest = rest; hero.size = rest ? 1.12f : 1; hero.yaw = rest ? TAU / 2 - .42f : clampf(G.vx * .05f, -.4f, .4f); hero.deck = now->s % 3;
    hero.shadow = game_floor(at.z, at.x, &hero.floor) && hero.floor <= at.y + .05f;
    const float blink = G.t / 4.2f - (int)(G.t / 4.2f);
    hero.pose = (pose_t){ RUNNING, G.phase, G.t, 0, clampf(G.vx * .035f, -.25f, .25f), 0, false };
    if (rest) { hero.pose.k = SIT; hero.pose.lean = 0; hero.pose.turn = fsin(G.t * .7f) * .25f; hero.pose.shut = blink > .965f; }
    else if (G.slide > 0) hero.pose.k = SLIDING;
    else if (!G.ground) { hero.pose.k = G.vy > 1 ? UP : DOWN; hero.pose.tilt = G.vy > 1 ? .32f : -.18f; }

    int n = 0, l = 0, r = 0;
    todo[n].kind = DO_CAT; todo[n++].i = 0;
    for (int i = 0; i < G.nroofs; i++) { // roughly from near to far
        if (G.roof[i].z > cam.c.z + 58) break;
        todo[n].kind = DO_DECK; todo[n++].i = i;
        const float to = G.roof[i].z + G.roof[i].l;
        while (l < G.nside[0] && G.side[0][l].z0 < to) { todo[n].kind = DO_LEFT; todo[n++].i = l++; }
        while (r < G.nside[1] && G.side[1][r].z0 < to) { todo[n].kind = DO_RIGHT; todo[n++].i = r++; }
    }
    todo[n].kind = DO_LIGHTS; todo[n++].i = 0;
    if (opt.glow) { todo[n].kind = DO_POOLS; todo[n++].i = 0; }
    r3d_begin(n, job);
}
