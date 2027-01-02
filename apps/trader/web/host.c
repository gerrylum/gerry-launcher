// The launcher's own drawing code with this app in it, for a browser. Build with web/build.sh
#include "ui.h"
#include "sound.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define OUT(name) __attribute__((export_name(#name))) name
const app_t *app_entry(const os_t *os);
void ui_open(int);
static uint16_t fb[SCR_W * SCR_H], buf[7360] __attribute__((aligned(16))), lens_room[42000] __attribute__((aligned(16))), *const lens_px = lens_room + 1008; // the lens reads a few pixels past its picture at the edge of the screen
static uint8_t rgba[SCR_W * SCR_H * 4];
static tint_t tint;
static void *grab(size_t n) { void *p = aligned_alloc(64, (n + 63) & ~(size_t)63); memset(p, 0, n); return p; }
static bool yes(void) { return true; }
static shelf_t card;
static uint8_t icon[ICON_KEPT], kept[APP_SAVED], fresh[APP_SAVED];
static size_t nkept;
static int wanted = -1;
static void want(int i) { wanted = i; }
static long drawn;
static void paint(const frame_t *f)
{
    static rect_t cuts[96];
    const rect_t *rs = f->rects; int n = f->nrects;
    if (!n) return;
    if (f->lens) { rect_t b = lens_box(f->lens); strip_t s = { lens_px, b.x1 - b.x0, b }; compose(ui_scene(), f, &s, &tint); n = cut_lens(f, cuts, 96); rs = cuts; }
    for (int i = 0; i < n; i++) {
        rect_t r = rs[i]; int w = r.x1 - r.x0, h = (7360 / w) & ~1;
        drawn += w * (r.y1 - r.y0);
        for (int y = r.y0; y < r.y1; y += h) {
            strip_t s = { buf, w, { r.x0, y, r.x1, y + h < r.y1 ? y + h : r.y1 } };
            if (f->lens && !i) draw_lens(f, lens_px, &s); else compose(ui_scene(), f, &s, &tint);
            for (int q = s.r.y0; q < s.r.y1; q++) memcpy(fb + q * SCR_W + r.x0, buf + (q - s.r.y0) * w, w * 2);
        }
    }
}
void *OUT(room)(int n) { return grab(n); }
int OUT(setup)(const void *assets, const void *letters, const void *saved, int nsaved, int minute)
{
    env = (env_t){ 2027, 1, 2, minute / 60, minute % 60, 1798900000, 78, false, { 0, 0 }, { 0, 0 }, "", 9, "1.1.10", true, false, 21400 };
    if (!ui_init(assets, letters, grab)) return 0;
    if (nsaved == APP_SAVED || nsaved > 0) { memcpy(kept, saved, nsaved); nkept = nsaved; }
    card = (shelf_t){ .state = CARD_READY, .n = 1, .size_mb = 31900, .app = { { "trader", "Star Freight", "trader.app", { 20, 18, 40, 168 }, true, 1, 900000, 1, icon } } };
    ui_load_app = want; ui_app_alloc = grab;
    ui_shelf(&card);
    sound_init(grab);
    ui_open(APPS);
    return 1;
}
int OUT(frame)(float dt, double ms) // 1 if the picture changed
{
    char id[16]; size_t n;
    if (wanted >= 0) { const int i = wanted; wanted = -1; ui_app_loaded(i, app_entry, 0, kept, nkept); }
    drawn = 0;
    const frame_t *f = ui_frame(dt, ms);
    const bool any = f->nrects;
    paint(f);
    ui_prefetch(yes);
    knock_t k[16];
    for (int i = 0, m = ui_knocks(k, 16); i < m; i++) sound_knock(&k[i]);
    if (ui_app_saved(id, fresh, &n)) { memcpy(kept, fresh, n); nkept = n; }
    if (any) for (int i = 0; i < SCR_W * SCR_H; i++) { const int q = fb[i]; rgba[i * 4] = (q >> 11) * 255 / 31; rgba[i * 4 + 1] = (q >> 5 & 63) * 255 / 63; rgba[i * 4 + 2] = (q & 31) * 255 / 31; rgba[i * 4 + 3] = 255; }
    return any;
}
int OUT(pixels)(void) { return drawn; }
void *OUT(picture)(void) { return rgba; }
void *OUT(memory_of_app)(void) { return kept; }
int OUT(memory_size)(void) { return nkept; }
void OUT(down)(float x, float y, double ms) { ui_down(x, y, ms); }
void OUT(move)(float x, float y, double ms) { ui_move(x, y, ms); }
void OUT(up)(void) { ui_up(); }
void OUT(home)(void) { ui_home(); }
void OUT(open_app)(void) { ui_open(APPS); }
void OUT(tilt)(float x, float y) { env.tilt[0] = x; env.tilt[1] = y; }
#include "game.h"
void *OUT(state)(void) { return &S; } // the game's own state, for tests
#ifdef TESTS
void test_page(int p, int a);
void test_star(int x, int y);
void OUT(star)(int x, int y) { test_star(x, y); }
void OUT(test)(int p, int a) { test_page(p, a); }
#endif
static int16_t pcm[2048];
void *OUT(sound)(int n, float volume) { memset(pcm, 0, sizeof pcm); sound_mix(pcm, n, volume); return pcm; }
