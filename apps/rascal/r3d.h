// A small 3D renderer. Shapes are worked out once a frame by both cores, and then drawn band by band straight into the launcher's strips.
// x right, y up, z into the screen.
#pragma once
#include "app.h"
#define TAU 6.2831853f
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
typedef struct { float x, y, z; } v3;
typedef struct { const uint8_t *pal, *lvl[6]; int log2, top; float per; } tex_t; // per: pixels to a world unit
typedef struct { const tex_t *t; uint16_t *lut; } mat_t;                         // lut: 16 steps of haze, 64 colours each
typedef struct { const uint8_t *d; int log2; } coat_t;
typedef struct ctx ctx_t;                                                        // what one core has worked out
enum { SIZE_FULL, SIZE_WIDE, SIZE_LOW, SIZES };                                  // every pixel, every second one across, every second one both ways
typedef struct { uint8_t size; bool tex, glow; } opt_t;
typedef struct { v3 c; float sp, cp, sr, cr, fx, fy; int w, h; } cam_t;
extern cam_t cam;
extern opt_t opt;
extern uint8_t fog_rgb[3];

bool r3d_memory(void *mem, size_t n);           // for the lists of shapes
void r3d_glow_picture(const uint8_t *p);        // 64 by 64
void r3d_camera(v3 at, float pitch, float roll);
void r3d_sky(const uint8_t *img, const uint16_t *pal, int w, int h, int ox, int oy, const uint16_t *ground); // ground: a colour for each screen row
void r3d_begin(int jobs, void (*run)(ctx_t *g, int job)); // the next picture. run is called from both cores while drawing
void r3d_draw(uint16_t *px, int stride, rect_t c);
void r3d_took(float *shapes_ms, float *pixels_ms, int *shapes); // of the last picture

void shape_flat(ctx_t *g, const v3 *p, int n, uint16_t colour, int bias);
void shape_tex(ctx_t *g, const v3 *p, const float *uv, int n, const mat_t *m, int bias);
void shape_glow(ctx_t *g, const v3 *p, const float rgb[3], int bias); // four corners, adds light
void shape_skin(ctx_t *g, const v3 *p, const float *uvb, int n, const coat_t *c, const uint16_t *ramps); // u, v, brightness 0 to 63
float haze(float z);                            // 0 to 1
uint16_t rgb16(float r, float g, float b);

#ifdef __XTENSA__
static inline int ifloor(float x) { int i; __asm__("floor.s %0, %1, 0" : "=a"(i) : "f"(x)); return i; }
static inline int iceil(float x) { int i; __asm__("ceil.s %0, %1, 0" : "=a"(i) : "f"(x)); return i; }
static inline uint32_t cycles(void) { uint32_t c; __asm__ volatile("rsr.ccount %0" : "=r"(c)); return c; }
#else
#include <math.h>
#include <time.h>
static inline int ifloor(float x) { return (int)floorf(x); }
static inline int iceil(float x) { return (int)ceilf(x); }
static inline uint32_t cycles(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 240000000ull + t.tv_nsec * 240ull / 1000); }
#endif
static inline float rcp(float x) { union { float f; uint32_t i; } u = { x }; u.i = 0x7EF127EA - u.i; for (int i = 0; i < 2; i++) u.f *= 2 - x * u.f; return u.f; } // 1 / x, to 1 in 80,000: a real division takes much longer
static inline float rsqrt(float x) { union { float f; uint32_t i; } u = { x }; u.i = 0x5F375A86 - (u.i >> 1); for (int i = 0; i < 2; i++) u.f *= 1.5f - x * .5f * u.f * u.f; return u.f; } // 1 / square root
static inline float fabs1(float x) { return __builtin_fabsf(x); }
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static inline float fsin(float x) { x *= 1 / TAU; x -= ifloor(x + .5f); float y = 8 * x * (1 - 2 * fabs1(x)); return y * (.225f * (fabs1(y) - 1) + 1); }
static inline float fcos(float x) { return fsin(x + TAU / 4); }
static inline v3 V(float x, float y, float z) { return (v3){ x, y, z }; }
static inline v3 sub3(v3 a, v3 b) { return V(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline float dot3(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline v3 cross3(v3 a, v3 b) { return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline v3 unit3(v3 a) { float r = rsqrt(dot3(a, a) + 1e-12f); return V(a.x * r, a.y * r, a.z * r); }
