// Glass renderer: draws the launcher's display list into RGB565 strips.
// Portable C: the same file runs on the ESP32-S3 and in the PC test.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app.h"
#define BEZEL 16

typedef struct { uint16_t w, h; const uint16_t *rgb; const uint8_t *a; const int8_t *nx, *ny; } asset_t;

enum { OP_GLASS, OP_RR, OP_MASK, OP_BLIT, OP_SPRITE, OP_GLYPH, OP_ARC, OP_CANVAS, OP_SCALED };
typedef struct __attribute__((packed)) {
    rect_t b;               // clipped bounds on screen
    uint8_t type, alpha;    // alpha is the tint strength for glass
    uint8_t r, g, bl, pad;
    uint16_t asset;
    int16_t p[5];           // x y w h r, in half pixels. Arc: centre, radius, half thickness, length (32767 = full circle). Mask: x y, and for a text that rolls its sides in whole pixels and how wide they fade. Canvas: x y w h in whole pixels, r. Scaled: x y in 1/8 px, source pixels per pixel in 1/4096
    uint16_t serial;        // tells reused text slots apart
} op_t;

typedef struct { rect_t b; float cx, cy, rx, ry, a; } lens_t;
typedef struct { const rect_t *rects; const op_t *ops; const lens_t *lens; uint16_t nrects, nops; float lx, ly; } frame_t;
typedef struct { uint16_t *px; int stride; rect_t r; } strip_t; // px[0] is (r.x0, r.y0)

#ifndef MAX_FROST
#define MAX_FROST 5
#endif
#ifndef MAX_CORNERS
#define MAX_CORNERS 14
#endif
#define MAX_DIGITS 5
#define MAX_SIDES 8
#define CORNER_CELLS 1400 // enough for a radius of 57 px
// One corner pixel: colour = (blur * s1 + wallpaper * s2 + k32) / 32, both read at the pixel's own position + off.
typedef struct { uint32_t k32; int16_t off; uint16_t w; } cell_t; // w: s1 (6 bits), s2 (5), outline cover 1..4 (3)
typedef struct { uint32_t key, used; int R; uint8_t first[64], n[64]; uint16_t start[64]; cell_t *cell[4]; } corner_t; // top left, top right, bottom left, bottom right
typedef struct {
    const uint16_t *wall, *blur;    // full-screen images, normally in PSRAM
    const asset_t *assets;
    float lx, ly;                   // direction of the light
    int epoch;                      // goes up when a cached picture is replaced
    bool moving_wall;               // a new wallpaper is spreading, so nothing that contains it is stored
    // Stored pictures. key 0 is an empty place; the least recently used one is replaced.
    uint32_t tick;
    struct { uint32_t key, used; uint16_t *img; } frost[MAX_FROST]; // blurred wallpaper, already tinted
    corner_t corner[MAX_CORNERS];
    struct { uint32_t key, used; int x, right; uint16_t *img; } side[MAX_SIDES]; // straight edges, 16 px wide and as tall as the screen
    struct { int asset, x, y; uint16_t *img; } digit[MAX_DIGITS]; // clock digits, already lit. asset -1 is empty
    int nfrost;                     // how many frost pictures may be used; the memory of the others is lent out
    void (*canvas)(const op_t *op, const strip_t *d, rect_t c); // draws OP_CANVAS, the part of an app that it draws itself
} scene_t;

// Everything about one glass colour under one light. Edge pixels become
// (blur * s1 + wallpaper * s2 + k32) / 32, so all the lighting maths is done once per depth.
typedef struct { uint32_t k32; uint8_t s1, s2, disp, cover; } edge_t;
typedef struct { uint32_t key; float lx, ly; int epoch, tr, tg, tb; const uint16_t *frost; edge_t e[4][BEZEL * 2 + 2]; } look_t; // left, right, top, bottom
enum { T_WALL = 9, T_LENS, T_SWAP, T_COUNT }; // after the operation types
typedef struct { look_t look[4]; int next; uint32_t cyc[T_COUNT]; } tint_t; // one per render core: small cache, and CPU cycles spent per kind of drawing

void glass_init(void);
uint32_t frost_key(const op_t *op);
bool glass_pools(scene_t *s, int digit_px, void *(*alloc)(size_t)); // memory for the stored pictures
void glass_light(scene_t *s, float lx, float ly);
void glass_wall_changed(scene_t *s, bool all);  // forget pictures of the old wallpaper. all: the tinted ones too
void *frost_lend(scene_t *s, uint32_t keep);      // gives away all but one of these pictures, 1288 KB in one piece
void frost_return(scene_t *s);
void frost_need(scene_t *s, uint32_t key);      // must be there before a frame with this glass is drawn
void frost_copy(scene_t *s, uint32_t key, int from, int n); // tint a run of new blur again
// Prepares what this display list could use, one thing at a time until more() says stop. False once nothing is missing.
bool bake_some(scene_t *s, const frame_t *f, bool (*more)(void));
void corner_need(scene_t *s, uint32_t key, int R);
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
