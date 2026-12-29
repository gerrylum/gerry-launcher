// Glass renderer: draws recorded launcher operations into RGB565 strips.
// Portable C: the same file runs on the ESP32-S3 and in the host check.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCR_W 368
#define SCR_H 448
#define BEZEL 16

typedef struct { int16_t x0, y0, x1, y1; } rect_t;            // half open
typedef struct { uint16_t w, h; const uint16_t *rgb; const uint8_t *a; const int8_t *nx, *ny; } asset_t;

enum { OP_GLASS, OP_RR, OP_MASK, OP_BLIT, OP_SPRITE, OP_GLYPH };
typedef struct __attribute__((packed)) {
    rect_t b;               // clipped bounds on screen
    uint8_t type, alpha;    // alpha is the tint strength for glass
    uint8_t r, g, bl, pad;
    uint16_t asset;
    int16_t p[5];           // x y w h r, in half pixels
    uint16_t pad2;
} op_t;

typedef struct { rect_t b; float cx, cy, rx, ry, a; } lens_t;
typedef struct { const rect_t *rects; const op_t *ops; const lens_t *lens; uint16_t nrects, nops; float lx, ly; } frame_t;
typedef struct { uint16_t *px; int stride; rect_t r; } strip_t; // px[0] is (r.x0, r.y0)

#define MAX_FROST 4
#define MAX_CORNERS 20
#define MAX_DIGITS 8
#define MAX_SIDES 24
// One corner pixel: colour = (blur * s1 + wallpaper * s2 + k32) / 32, both read at the pixel's own position + off.
typedef struct { uint32_t k32; int16_t off; uint16_t w; } cell_t; // w: s1 (6 bits), s2 (5), outline cover 1..4 (3)
typedef struct { uint32_t key; int R; uint8_t first[64], n[64]; uint16_t start[64]; cell_t *cell[4]; } corner_t; // top left, top right, bottom left, bottom right
typedef struct {
    const uint16_t *wall, *blur;    // full-screen images, normally in PSRAM
    const asset_t *assets;
    struct { uint32_t key; const uint16_t *img; } frost[MAX_FROST]; // blur already tinted, one per glass colour
    // Prepared for the resting light. A tilted light falls back to working things out per pixel.
    float lx, ly;
    corner_t *corner[MAX_CORNERS];
    struct { int asset, x, y; uint16_t *img; } digit[MAX_DIGITS]; // clock digits, already lit
    struct { uint32_t key; int x, right; uint16_t *img; } side[MAX_SIDES]; // straight left or right edges, 16 px wide and as tall as the screen
    int nfrost, ncorner, ndigit, nside;
} scene_t;

// Everything about one glass colour under one light. Edge pixels become
// (blur * s1 + wallpaper * s2 + k32) / 32, so all the lighting maths is done once per depth.
typedef struct { uint32_t k32; uint8_t s1, s2, disp, cover; } edge_t;
typedef struct { uint32_t key; float lx, ly; int tr, tg, tb; const uint16_t *frost; edge_t e[4][BEZEL * 2 + 2]; } look_t; // left, right, top, bottom
enum { T_WALL = 6, T_LENS, T_SWAP, T_COUNT }; // after the six operation types
typedef struct { look_t look[4]; int next; uint32_t cyc[T_COUNT]; } tint_t; // one per render core: small cache, and CPU cycles spent per kind of drawing

void glass_init(void);
uint32_t frost_key(const op_t *op);
void frost_bake(const scene_t *s, const op_t *op, uint16_t *out); // tint the whole blurred wallpaper
// Prepares everything one display list needs. Safe to call again: only new things are built.
bool prepare(scene_t *s, const frame_t *f, void *(*alloc)(size_t));
void draw_wall(const scene_t *s, const strip_t *d);
void draw_op(const scene_t *s, const frame_t *f, const op_t *op, const strip_t *d, tint_t *t);
void draw_lens(const frame_t *f, const uint16_t *src, const strip_t *d); // src holds the lens box, unlensed
void compose(const scene_t *s, const frame_t *f, const strip_t *d, tint_t *t); // wallpaper + operations
// o = (a * s1 + b * s2 + k32) / 32 for n pixels, s1 + s2 <= 32. b may be NULL. k32 holds 1/32 steps, spread like the pixels.
void mix_run(uint16_t *o, const uint16_t *a, uint32_t s1, const uint16_t *b, uint32_t s2, uint32_t k32, int n);
void mix_plain(uint16_t *o, const uint16_t *a, uint32_t s1, const uint16_t *b, uint32_t s2, uint32_t k32, int n); // the same without the vector unit
void swap_bytes(uint16_t *px, int n); // the panel wants big-endian pixels. px 16-byte aligned, may round n up to 16
int cut_lens(const frame_t *f, rect_t *out, int max); // dirty areas without the lens box, which is out[0]
rect_t lens_box(const lens_t *l); // even aligned

// Trace file access
typedef struct { const uint8_t *base; int ngest, nassets, font_small, font_big; } trace_t;
bool trace_open(trace_t *t, const void *data, asset_t *assets, int max_assets);
const char *trace_gesture(const trace_t *t, int i, const uint8_t **frames, int *n);
const uint8_t *trace_next(const uint8_t *p, frame_t *f); // returns the following frame
const uint16_t *trace_wall(const trace_t *t, int which);
