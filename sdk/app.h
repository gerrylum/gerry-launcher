// What an app on the memory card and the launcher know about each other. An app includes only this file.
// Any change to app_t or os_t needs a new APP_API, and then every app has to be built again.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define APP_API 1
#define SCR_W 368
#define SCR_H 448

typedef struct { int16_t x0, y0, x1, y1; } rect_t; // half open
typedef struct {
    float speed;  // how hard: 1 is a touch, 20 a hard throw
    float after;  // seconds from now
    float pitch;  // 1 is a large die, more is smaller
    bool dice;    // a sharper clack, as of two dice, instead of a knock on the tray
} knock_t;
typedef struct { int year, month, day, hour, min; } app_time_t; // month and day from 1

// The launcher's fonts: size, then weight in hundreds. From 50 on only digits, ":", "-" and the degree sign.
// "\1" in a text is a degree sign and "\2" an apostrophe.
enum { FONT_20_5, FONT_20_6, FONT_21_5, FONT_21_6, FONT_22_5, FONT_22_6, FONT_22_7, FONT_23_5, FONT_23_6, FONT_24_6, FONT_25_6, FONT_26_6, FONT_28_7, FONT_30_7, FONT_50_6, FONT_68_6, FONT_104_6 };
enum { ALIGN_LEFT, ALIGN_MIDDLE, ALIGN_RIGHT };
enum { TOUCH_TAP, TOUCH_DRAG, TOUCH_ALL }; // TOUCH_DRAG: moving the finger goes to drag() and not to the launcher, a tap still goes to tap(). Only a swipe to the right from the left edge leaves the app:
                                  // touch(0, 0, 0, 0, 0, TOUCH_ALL) gives drag() that one too, for this frame, and then only the button leaves. Launchers before 1.1.10 ignore it
#define APP_IDS 140               // drawn things are numbered 0 to 139 by the app

typedef struct { uint8_t c, w, y0, h; uint32_t adv, bits[2]; } glyph_t;  // adv in 1/256 px; one 8-bit picture at a whole and one at a half pixel, as offsets
typedef struct { uint8_t a, b; int16_t k; } kern_t;                      // k in 1/32 px, sorted by a, then b

typedef struct { // what the launcher does for an app
    uint32_t api;
    void *(*alloc)(size_t n);                                           // slow, large memory. Cleared up by the launcher. 0 if there is none left
    int (*print)(char *out, size_t size, const char *format, ...);      // snprintf
    void (*log)(const char *line);                                      // to the serial port
    void (*now)(app_time_t *t);
    void (*tilt)(float *right, float *down);                            // 1 is 30 degrees
    void (*save)(const void *data, size_t n);                           // up to APP_SAVED bytes, handed to start() next time
    void (*knock)(const knock_t *k);
    void (*sound_soon)(void);                                           // the speaker takes a moment to start
    // Only in start(). Everything handed over must stay where it is. The result is what the calls below take, -1 if there are too many
    int (*add_font)(int height, int nglyphs, const glyph_t *g, int nkern, const kern_t *k, const uint8_t *pictures);
    int (*add_picture)(int w, int h, const uint16_t *rgb565, const uint8_t *alpha); // rgb565 0 for a stencil
    // Only in view(). Positions in pixels, colours 0xRRGGBB, opacity 0 to 1. The same id in the next frame is the same thing,
    // so that only what changed is drawn again. Later things cover earlier ones.
    void (*box)(int id, float x, float y, float w, float h, float radius, uint32_t rgb, float opacity);
    void (*ring)(int id, float cx, float cy, float radius, float half_width, float part, uint32_t rgb, float opacity); // part: 1 is all of it
    void (*text)(int id, const char *s, float x, float y, int font, uint32_t rgb, float opacity, int align); // y is the middle
    int (*text_width)(const char *s, int font);
    void (*picture)(int id, int picture, float cx, float cy, float opacity);
    void (*stencil)(int id, int picture, float cx, float cy, uint32_t rgb, float opacity);
    void (*glass)(int id, float x, float y, float w, float h, float radius, uint32_t tint); // tint: strength in the top byte, then the colour
    void (*canvas)(int id, int tag, float x, float y, int w, int h);   // one area that the app draws itself, see changed() and draw()
    void (*touch)(float x, float y, float w, float h, int action, int kind); // later areas are above earlier ones
} os_t;
#define APP_SAVED 64
#define APP_SCRATCH (4 * SCR_W * SCR_H * 2) // bytes lent to scratch()
#define APP_MAX_RECTS 16

typedef struct { // what an app does. All but start() and view() may be 0
    uint32_t api;                               // APP_API
    bool (*start)(const void *saved, size_t n); // once after loading. n is 0 the first time ever. False: something is wrong
    void (*show)(void);                         // the app was opened, maybe not for the first time
    void (*scratch)(void *mem);                 // APP_SCRATCH bytes of slow memory, or 0 when the launcher takes them back. Only for apps with "plain" in app.json
    bool (*idle)(void);                         // time to prepare something, at most 10 ms or so. False when there is nothing left to do. The app appears once everything is ready
    bool (*step)(float dt, double ms);          // before each frame. True while something moves
    void (*view)(void);                         // says what is on the screen, every frame
    void (*tap)(int action);
    void (*drag)(int action, float dx, float dy, bool end);
    bool (*back)(void);                         // the button was pressed: true if the app went back a page, false to leave it
    bool (*wants_motion)(void);
    bool (*motion)(float gx, float gy, float gz, float dt); // the board's own movement in g, without gravity. True while it does something
    int (*changed)(int tag, rect_t *out);       // after view(): what needs drawing in the canvas, up to APP_MAX_RECTS areas. They are widened to eight pixels
    void (*draw)(int tag, uint16_t *px, int stride, rect_t c); // px is where the canvas' pixel 0, 0 is. Fills all of c, for which both cores call it at once
} app_t;

const app_t *app_entry(const os_t *os);          // the app's first and only entrance. The launcher keeps os for good

/* ---------- for the code of an app ---------- */
#ifdef __XTENSA__
#define APP_STR2(x) #x
#define APP_STR(x) APP_STR2(x)
#define APP_SLOW __attribute__((section(".slowbss." APP_STR(__COUNTER__)))) // large tables that start as zeros. Other variables are in fast memory, of which there is little
#define APP_FAST __attribute__((section(".fast." APP_STR(__COUNTER__))))    // constants that are read all the time
static inline int app_core(void) { int id; __asm__("rsr.prid %0" : "=r"(id)); return id >> 13 & 1; }
#else
#define APP_SLOW
#define APP_FAST
static inline int app_core(void) { return 0; }
#endif
#define APP_HOT __attribute__((optimize("O3")))
// The contents of a file, aligned to 16 bytes: APP_FILE(name, "file.bin"); then name[] and name##_end[]
#define APP_FILE(name, path) __asm__(".section .rodata." #name ",\"a\"\n.balign 16\n.global " #name "\n" #name ":\n.incbin \"" path "\"\n.global " #name "_end\n" #name "_end:\n.byte 0\n.previous\n"); \
    extern const uint8_t name[] __attribute__((visibility("hidden"))), name##_end[] __attribute__((visibility("hidden")))
