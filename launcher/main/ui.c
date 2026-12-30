#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#ifdef ESP_PLATFORM
#include "esp_attr.h" // EXT_RAM_BSS_ATTR: big tables that are read now and then live in PSRAM, so Wi-Fi fits in internal memory
#else
#define EXT_RAM_BSS_ATTR
#endif

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define LEN(a) ((int)(sizeof(a) / sizeof *(a)))
#define PI2 6.2831853f
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float mix(float a, float b, float t) { return a + (b - a) * t; }
static float ramp(float t, float a, float b) { return clampf((t - a) / (b - a), 0, 1); }
static int rnd(float v) { return (int)floorf(v + .5f); }

#define WHITE 0xFFFFFF
#define INK 0x0C1016
#define SMOKE 0x6B0A0D14u // tint strength, then colour
#define RGB(r, g, b) ((uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))
enum { FIRST_DIGIT = IMG_COUNT, FIRST_TEXT = IMG_COUNT + DIGITS, MAX_TEXT = 160, FIRST_OWN = FIRST_TEXT + MAX_TEXT, MAX_OWN = 64, FIRST_ICON = FIRST_OWN + MAX_OWN, FIRST_KEY = FIRST_ICON + MAX_SHELF * 3, KEY_PICS = 100, MAX_ASSETS = FIRST_KEY + KEY_PICS * 2 };
enum { OWN_FONTS = 12, MAX_APPS = APPS + MAX_SHELF }; // apps from APPS on are on the memory card
_Static_assert(FONTS == FONT_104_6 + 1 && F104_6 == FONT_104_6 && F50_6 == FONT_50_6 && F20_5 == FONT_20_5, "the names in app.h");
#define TEXT_BYTES (320 * 1024)

env_t env = { 2026, 1, 1, 0, 0, 0, -1, false, { 0, 0 }, { 0, 0 }, "", 0, "", false, false, -1, 0 };
EXT_RAM_BSS_ATTR net_t net;
town_t place;
bool ui_fahrenheit;
void (*ui_set_clock)(void);
void (*ui_net)(int cmd, const char *a, const char *b);
talk_t talk;
char ui_server[TALK_SERVER];
bool ui_anywhere;
void (*ui_talk)(int what);
EXT_RAM_BSS_ATTR rec_t rec;
EXT_RAM_BSS_ATTR tapes_t tapes;
void (*ui_tape)(const tape_order_t *o);
static void ask(int cmd, const char *a, const char *b) { if (ui_net) ui_net(cmd, a, b); }

/* ---------- assets ---------- */
typedef struct { const glyph_t *g; const kern_t *k; int n, nk, h; const uint8_t *from; } font_t;
static const uint8_t *flash;
EXT_RAM_BSS_ATTR static asset_t A[MAX_ASSETS];
static font_t font[FONTS + OWN_FONTS];
static uint8_t digit_oy[DIGITS];
EXT_RAM_BSS_ATTR static struct { char s[44]; int font; } text_of[MAX_TEXT];
static uint8_t *text_mem;
static int ntext, text_used;
static uint16_t text_serial;
static scene_t scene;
static uint16_t *wall_px, *blur_px;
scene_t *ui_scene(void) { return &scene; }
static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static const uint16_t *wallpaper(int i, int blurred) { return (const uint16_t *)(flash + u32(flash + 16 + (i * 2 + blurred) * 4)); }

static int kern(const font_t *f, int a, int b)
{
    int key = a << 8 | b, lo = 0, hi = f->nk - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2, k = f->k[m].a << 8 | f->k[m].b;
        if (k == key) return f->k[m].k * 8;
        if (k < key) lo = m + 1; else hi = m - 1;
    }
    return 0;
}
static const glyph_t *glyph(const font_t *f, int c)
{
    if (f->n == 97) return &f->g[c == 1 ? 95 : c == 2 ? 96 : c >= 32 && c < 127 ? c - 32 : 0];
    for (int i = 0; i < f->n; i++) if (f->g[i].c == c) return &f->g[i];
    return &f->g[0];
}
// A whole string as one picture, made the first time it is needed. \1 is a degree sign, \2 an apostrophe.
static int text_asset(const char *s, int fi)
{
    for (int i = 0; i < ntext; i++) if (text_of[i].font == fi && !strcmp(text_of[i].s, s)) return FIRST_TEXT + i;
    const font_t *f = &font[fi];
    int width = 0;
    for (const char *c = s; *c; c++) width += glyph(f, *c)->adv + (c[1] ? kern(f, *c, c[1]) : 0);
    int w = ((width + 255) >> 8) + 4, h = f->h;
    if (ntext == MAX_TEXT || text_used + w * h > TEXT_BYTES || strlen(s) >= sizeof text_of[0].s) return -1;
    uint8_t *px = text_mem + text_used;
    memset(px, 0, w * h);
    int pen = 2 * 256;
    for (const char *c = s; *c; c++) {
        const glyph_t *g = glyph(f, *c);
        int at = (pen + 64) >> 7, x0 = (at >> 1) - 3; // half pixels
        const uint8_t *src = f->from + g->bits[at & 1];
        for (int y = 0; y < g->h; y++) for (int x = 0; x < g->w; x++) {
            int X = x0 + x, v = src[y * g->w + x];
            if (!v || X < 0 || X >= w) continue;
            uint8_t *d = &px[(g->y0 + y) * w + X];
            v += *d;
            *d = v > 255 ? 255 : v;
        }
        pen += g->adv + (c[1] ? kern(f, *c, c[1]) : 0);
    }
    strcpy(text_of[ntext].s, s);
    text_of[ntext].font = fi;
    A[FIRST_TEXT + ntext] = (asset_t){ w, h, 0, px, 0, 0 };
    text_used += (w * h + 3) & ~3;
    return FIRST_TEXT + ntext++;
}

/* ---------- springs and state ---------- */
typedef struct { float x, v, t, k, c; bool held; } spring_t;
#define SPRING(x, k, c) { x, 0, x, k, c, false }
static struct { spring_t sheet, ctl, card, app, lens, bubx, buby, ready, slide, scroll, wheel[3], tab, view, laps, alarm, press[MAX_APPS], tog[3], lamp[4], sw[6]; } S; // slide: the sheet's rows, scroll: a page, both in 100 px
static struct {
    int app, wall;
    float bri, vol, song, song_dt;
    double now;
    bool play;
    int page, list_from; // page within an app; first network shown
    char joining[33];
    uint8_t on, lamps; // bits: wi-fi, nothing, sounds
    uint8_t dim, off, off_usb, zone;
    bool raise, twelve, look;
    int which;         // the app whose page is open
    double asked;      // when "Clear" was tapped the first time
    bool cleared;
} st = { .dim = 1, .off = 1, .off_usb = 1, .raise = true, .look = true, .app = -1, .bri = .8f, .vol = .55f, .song = 74, .play = true, .on = 5, .lamps = 5 };
static struct { bool on; int wall; float x, y, r; } spread_;
enum { P_MAIN, P_CLOCK, P_WIFI, P_NETWORK, P_KEYS, P_TOWNS, P_CARD, P_SCREEN, P_SOUND, P_TIME, P_ZONE, P_APPS, P_APP, P_UPDATE, P_ABOUT, P_ERASE, P_NAME, P_TAPE, PAGES };
// the apps on the card, and the one of them that is in memory
EXT_RAM_BSS_ATTR static shelf_t shelf;
enum { RUN_NONE, RUN_LOADING, RUN_PREPARING, RUN_READY, RUN_FAILED };
static struct {
    int app, state; // which one, counted like the launcher's own from APPS on
    const app_t *a;
    const char *why;
    double since;
    int fonts, pictures;
    bool full, lent, moving, wake;  // full: it covers the whole screen. lent: it has the memory of the frosted pictures
    double rest;
    struct { bool shown; int tag, x, y, w, h; } canvas;
    rect_t panel;                   // the opening app's edges
    knock_t knock[16];
    int nknocks;
} run = { .app = -1 };
static bool moving;
static struct { char id[16]; uint8_t data[APP_SAVED]; int n; bool dirty; double since; } keep;
enum { SH_OFF, SH_ONCE, SH_LOCK };
static struct {
    char text[65];
    int n, shift, symbols, key; // key: the one under the finger, -1 for none
    int part;                   // of the page that is touched, -1 for none
    int from;                   // symbols page to go back to after a slide from 123, -1 otherwise
    bool town, server, naming, repeated, moved, fresh; // none of the first three: a password
    double since;
} kb = { .key = -1, .part = -1 };
static bool redraw_all;
/* the timers and the stopwatch; their screens are further down */
enum { MAX_TIMERS = 4, NAME = 15, MAX_LAPS = 99 };
enum { TIMER_RUNS, TIMER_PAUSED, TIMER_DONE };
typedef struct { int state, total; double end, left; char name[NAME]; } ctimer_t; // total in s. end: when it runs out, or when it did; left while paused, both in ms
enum { TV_SET, TV_ONE, TV_LIST };
static struct {
    ctimer_t t[MAX_TIMERS];
    int n, view, one;          // view of the timers' half, and the timer that is shown large
    bool watch;                // the stopwatch's half is shown
    uint8_t set[3];            // hours, minutes and seconds of the last one, kept over a restart
    char name[NAME];           // of the next one
    double rang, chime;        // when the alarm began, and its next sound
    int strike;                // what the speaker has to do: 1 a round of the alarm, -1 be silent
    bool hushed;
    float shaken;
    bool on;                   // the stopwatch runs
    double since, before;      // ... since then, and what it had measured before that
    int laps;
    double lap[MAX_LAPS];      // the time at the end of each
} tm = { .set = { 0, 5, 0 } };

/* the recorder; its screens are further down too */
enum { WAVE = 28 };
static struct {
    char file[TAPE_NAME];      // the recording whose page is open
    int spot, turn, beat;      // where it plays, in ms; the number of the last order to play it
    bool plays, held;          // it was told to play; a finger moves the spot
    double asked, said;        // when "Delete" was tapped the first time; since when what went wrong is shown
    const char *why, *old;     // old: it was shown long enough
    float wave[WAVE];          // how loud it was, the last one is now
} vr;
static bool recording(void) { return rec.state == TAPE_STARTS || rec.state == TAPE_RECORDS; }

static void springs_init(void)
{
    S.sheet = (spring_t)SPRING(0, 230, 23); S.ctl = (spring_t)SPRING(0, 250, 24); S.card = (spring_t)SPRING(1, 300, 29);
    S.app = (spring_t)SPRING(0, 210, 25); S.lens = (spring_t)SPRING(0, 420, 24);
    S.ready = (spring_t)SPRING(0, 260, 32); S.slide = S.scroll = (spring_t)SPRING(0, 60, 15.5f);
    for (int i = 0; i < 3; i++) S.wheel[i] = (spring_t)SPRING(tm.set[i], 120, 21);
    S.tab = (spring_t)SPRING(tm.watch, 300, 32); S.view = (spring_t)SPRING(1, 260, 30); S.laps = (spring_t)SPRING(0, 220, 28); S.alarm = (spring_t)SPRING(0, 200, 27);
    S.bubx = S.buby = (spring_t)SPRING(0, 90, 9);
    for (int i = 0; i < MAX_APPS; i++) S.press[i] = (spring_t)SPRING(1, 520, 20);
    for (int i = 0; i < 3; i++) S.tog[i] = (spring_t)SPRING(st.on >> i & 1, 300, 24);
    for (int i = 0; i < 4; i++) S.lamp[i] = (spring_t)SPRING(st.lamps >> i & 1, 300, 24);
    for (int i = 0; i < LEN(S.sw); i++) S.sw[i] = (spring_t)SPRING(0, 420, 34);
}
static bool step(float dt)
{
    spring_t *all = (spring_t *)&S;
    int n = (int)ceilf(dt / .004f);
    bool moving = false;
    if (n < 1) n = 1;
    float h = dt / n;
    for (int i = 0; i < (int)(sizeof S / sizeof *all); i++) {
        spring_t *s = &all[i];
        if (s->held) { moving = true; continue; }
        if (s->x == s->t && s->v == 0) continue;
        for (int k = 0; k < n; k++) { s->v += (-s->k * (s->x - s->t) - s->c * s->v) * h; s->x += s->v * h; }
        if (fabsf(s->x - s->t) < .0006f && fabsf(s->v) < .006f) { s->x = s->t; s->v = 0; } else moving = true;
    }
    return moving;
}

/* ---------- display list ---------- */
enum { DG0 = 1, DATE = DG0 + 5, CARD0, DOT0 = CARD0 + 4, C0 = DOT0 + 4, SHEET = C0 + 24, IC0, IL0 = IC0 + MAX_APPS, CTL = IL0 + MAX_APPS, BR, VO = BR + 3, SB = VO + 3,
       TB0 = SB + 3, TI0 = TB0 + 3, TL0 = TI0 + 3, BAT = TL0 + 3, APPV, APPI, APPN, APPT, APPR, BAR, NOTE, NOTEB, SOON, SOON_T = SOON + 2, ALARM = SOON_T + 8, STEPS = ALARM + 14, SKY = STEPS + 2, BACK = SKY + 6, V0 = BACK + 2, V0_END = V0 + APP_IDS };
enum { MAX_IDS = 336 };
_Static_assert((int)V0_END <= (int)MAX_IDS, "ids");
#define MAX_ITEMS 200
typedef struct { op_t op; uint16_t id; } item_t;
EXT_RAM_BSS_ATTR static item_t list[2][MAX_ITEMS];
static int count[2], cur;
static struct { float a, x, y, cx0, cy0, cx1, cy1; } G; // group: opacity, offset, clip
static float light_x, light_y, was_lx, was_ly;

static op_t *push(int id, int type, float x0, float y0, float x1, float y1)
{
    static op_t none;
    int a = MAX(MAX(0, (int)floorf(x0)), (int)ceilf(G.cx0)), b = MAX(MAX(0, (int)floorf(y0)), (int)ceilf(G.cy0));
    int c = MIN(MIN(SCR_W, (int)ceilf(x1)), (int)floorf(G.cx1)), d = MIN(MIN(SCR_H, (int)ceilf(y1)), (int)floorf(G.cy1));
    if (c <= a || d <= b || count[cur] == MAX_ITEMS) return &none;
    item_t *it = &list[cur][count[cur]++];
    memset(it, 0, sizeof *it);
    it->id = id;
    it->op.type = type;
    it->op.b = (rect_t){ a, b, c, d };
    return &it->op;
}
static uint8_t opacity(float a) { return (uint8_t)rnd(roundf(a * G.a * 50) * 5.1f); }
static void colour(op_t *o, uint32_t c, uint8_t a) { o->r = c >> 16; o->g = c >> 8; o->bl = c; o->alpha = a; }

static void glass(int id, float fx, float fy, float fw, float fh, float r, uint32_t tint)
{
    int w = rnd(fx + fw), h = rnd(fy + fh), x = rnd(fx), y = rnd(fy);
    w -= x; h -= y;
    if (w < 4 || h < 4) return;
    op_t *o = push(id, OP_GLASS, x - 1, y - 1, x + w + 1, y + h + 1);
    colour(o, tint, tint >> 24);
    o->p[0] = x * 2; o->p[1] = y * 2; o->p[2] = w * 2; o->p[3] = h * 2; o->p[4] = rnd(r) * 2;
}
static void rr(int id, float x, float y, float w, float h, float r, uint32_t c, float al)
{
    int X = rnd((x + G.x) * 2), Y = rnd((y + G.y) * 2), W = rnd(w * 2), H = rnd(h * 2);
    uint8_t a = opacity(al);
    if (!a || W <= 0) return;
    op_t *o = push(id, OP_RR, X * .5f - 1, Y * .5f - 1, (X + W) * .5f + 1, (Y + H) * .5f + 1);
    colour(o, c, a);
    o->p[0] = X; o->p[1] = Y; o->p[2] = W; o->p[3] = H; o->p[4] = rnd(r * 2);
}
static void arc(int id, float cx, float cy, float R, float th, float f, uint32_t c, float al)
{
    uint8_t a = opacity(al);
    if (!a) return;
    int X = rnd((cx + G.x) * 2), Y = rnd((cy + G.y) * 2);
    float e = R + th + 1;
    op_t *o = push(id, OP_ARC, X * .5f - e, Y * .5f - e, X * .5f + e, Y * .5f + e);
    colour(o, c, a);
    o->p[0] = X; o->p[1] = Y; o->p[2] = rnd(R * 2); o->p[3] = rnd(th * 2); o->p[4] = f >= 1 ? 32767 : rnd(MAX(f, 0) * 32766);
}
static void text(int id, const char *s, float x, float y, int fi, uint32_t c, float al, int align) // align 0 left, 1 middle, 2 right
{
    uint8_t a = opacity(al);
    int t = a ? text_asset(s, fi) : -1;
    if (t < 0) return;
    int X = rnd(x + G.x - A[t].w * align * .5f), Y = rnd(y + G.y - A[t].h * .5f);
    op_t *o = push(id, OP_MASK, X, Y, X + A[t].w, Y + A[t].h);
    colour(o, c, a);
    o->asset = t; o->serial = text_serial;
    o->p[0] = X * 2; o->p[1] = Y * 2;
}
static void image(int id, int img, float cx, float cy, float al)
{
    uint8_t a = opacity(al);
    if (!a) return;
    int X = rnd(cx + G.x) - A[img].w / 2, Y = rnd(cy + G.y) - A[img].h / 2;
    op_t *o = push(id, OP_BLIT, X, Y, X + A[img].w, Y + A[img].h);
    o->alpha = a; o->asset = img;
    o->p[0] = X * 2; o->p[1] = Y * 2;
}
static void mask(int id, int img, float cx, float cy, uint32_t c, float al)
{
    uint8_t a = opacity(al);
    if (!a) return;
    int X = rnd(cx + G.x) - A[img].w / 2, Y = rnd(cy + G.y) - A[img].h / 2;
    op_t *o = push(id, OP_MASK, X, Y, X + A[img].w, Y + A[img].h);
    colour(o, c, a);
    o->asset = img;
    o->p[0] = X * 2; o->p[1] = Y * 2;
}
static void app_icon(int id, int app, float cx, float cy, float w, float al)
{
    int size = MAX(0, MIN(19, rnd(w / 2) - 20)), z = 40 + size * 2, own = FIRST_ICON + (app - APPS) * 3;
    if (app < APPS) { image(id, app * 20 + size, cx, cy, al); return; }
    for (int i = 0; i < 3; i++) if (A[own + i].w == z) { image(id, own + i, cx, cy, al); return; }
    uint8_t a = opacity(al); // apps of the card only have the sizes at which icons rest. Between those the largest is scaled
    if (!a) return;
    int X = rnd(cx + G.x) - z / 2, Y = rnd(cy + G.y) - z / 2;
    op_t *o = push(id, OP_SPRITE, X, Y, X + z, Y + z);
    o->alpha = a; o->asset = own;
    o->p[0] = X * 2; o->p[1] = Y * 2; o->p[2] = z * 2;
}
static void digit(int id, int d, float x, float y)
{
    uint8_t a = opacity(1);
    if (!a) return;
    const asset_t *m = &A[FIRST_DIGIT + d];
    int X = rnd(x + G.x), Y = rnd(y + G.y) + digit_oy[d];
    op_t *o = push(id, OP_GLYPH, X, Y, X + m->w, Y + m->h);
    o->alpha = a; o->asset = FIRST_DIGIT + d;
    o->p[0] = X * 2; o->p[1] = Y * 2;
}

/* ---------- things to touch ---------- */
enum { H_NONE, H_APP, H_TOGGLE, H_BRIGHT, H_VOLUME, H_SEEK, H_PLAY, H_RESTART, H_LAMP, H_REC, H_WALL, H_CLOCK, H_UP, H_DN, H_DAY, H_MONTH, H_YEAR, H_DONE,
       H_BACK, H_KEY, H_WIFI, H_SCAN, H_MORE, H_AP, H_JOIN, H_FORGET, H_TOWN, H_PLACE, H_UNIT, H_CARD, H_LOOK, H_OWN, H_OWN_DRAG,
       H_PAGE, H_DIM, H_OFF, H_OFF_USB, H_RAISE, H_TWELVE, H_DEGREES, H_ZONE, H_TEST, H_ARRANGE, H_SHOW, H_SHIFT, H_CLEAR, H_CHECK, H_UPDATE, H_STOP, H_DAILY, H_SYSTEM, H_TALK, H_REPLAY, H_SERVER,
       H_TAB, H_WHEEL, H_PRESET, H_START, H_NEW, H_LIST, H_ONE, H_PAUSE, H_CANCEL, H_MINUTE, H_NAME, H_NAMED, H_SPELL, H_GO, H_LAP, H_AGAIN, H_SILENT, H_SOON, H_TAPE, H_PLAYS, H_SPOT, H_DELETE };
typedef struct { float x, y, w, h; int kind, i; float left; } hit_t;
EXT_RAM_BSS_ATTR static hit_t hits_[48];
static int nhits;
static void hit(float x, float y, float w, float h, int kind, int i)
{
    float a = MAX(y + G.y, G.cy0), b = MIN(y + G.y + h, G.cy1); // what is scrolled away can't be touched
    if (nhits < LEN(hits_) && b > a) hits_[nhits++] = (hit_t){ x + G.x, a, w, b - a, kind, i, G.x };
}
static bool quiet(int kind) { return kind == H_WHEEL || kind == H_BRIGHT || kind == H_VOLUME || kind == H_SEEK || kind == H_SPOT || kind == H_KEY || kind == H_OWN_DRAG; } // no lens over these
static bool is_drag(int kind) { return kind == H_BRIGHT || kind == H_VOLUME || kind == H_SEEK || kind == H_SPOT; }

/* ---------- screens ---------- */
static const float CX[3] = { 76, 184, 292 };
static const char *const DAY[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const MON[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
static const struct { float f; uint32_t c; } RING[3] = { { .82f, RGB(255, 84, 112) }, { .64f, RGB(79, 224, 168) }, { .91f, RGB(77, 184, 255) } };
static int weekday(int y, int m, int d) { static const int8_t t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 }; y -= m < 3; return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7; }
static int days_in(int y, int m) { return m == 2 ? 28 + ((y % 4 == 0 && y % 100) || y % 400 == 0) : 30 + ((m + (m > 7)) & 1); }
static uint8_t slot[MAX_APPS]; // place of each app in the sheet; the first three are on the home screen
enum { HIDDEN = 255 };
static uint8_t row_of[MAX_APPS]; // every app that is there, in order, hidden ones too
static int nshown;
static order_t order;
order_t *ui_order(void) { return &order; }
static int napps(void) { return APPS + shelf.n; }
static const char *app_name(int i) { return i < APPS ? APP[i].name : shelf.app[i - APPS].name; }
static uint32_t app_tint(int i)
{
    if (i < APPS) return (uint32_t)APP[i].a << 24 | RGB(APP[i].r, APP[i].g, APP[i].b);
    const uint8_t *t = shelf.app[i - APPS].tint;
    return (uint32_t)t[3] << 24 | RGB(t[0], t[1], t[2]);
}
static const char *app_id(int i)
{
    static char own[3] = "#";
    if (i >= APPS) return shelf.app[i - APPS].id;
    own[1] = '0' + i;
    return own;
}
static int known(const char *id) { for (int k = 0; k < MAX_KNOWN; k++) if (!strcmp(order.app[k].id, id)) return k; return -1; }
static int with_id(const char *id) // the app, or -1 if it is not there
{
    if (id[0] == '#') return id[1] >= '0' && id[1] < '0' + APPS && !id[2] ? id[1] - '0' : -1;
    for (int i = 0; i < shelf.n; i++) if (!strcmp(shelf.app[i].id, id)) return APPS + i;
    return -1;
}
static void enlist(const char *id, bool first)
{
    int n = 0;
    while (n < MAX_KNOWN && order.app[n].id[0]) n++;
    if (n == MAX_KNOWN) { // forget one that is not there
        for (n = 0; n < MAX_KNOWN && with_id(order.app[n].id) >= 0; n++) {}
        if (n == MAX_KNOWN) return;
        memmove(&order.app[n], &order.app[n + 1], (MAX_KNOWN - 1 - n) * sizeof order.app[0]);
        n = MAX_KNOWN - 1;
    }
    if (first) { memmove(&order.app[1], &order.app[0], n * sizeof order.app[0]); n = 0; }
    memset(&order.app[n], 0, sizeof order.app[n]);
    snprintf(order.app[n].id, sizeof order.app[n].id, "%s", id);
}
static void place_apps(void) // assistant, weather, timer, music and the rest, as long as nobody changes that. The first app that ever comes from a card goes in front, others to the end
{
    static const uint8_t ORDER[APPS] = { 9, 1, 2, 0, 3, 4, 5, 6, 7, 8 };
    bool any = false;
    for (int k = 0; k < MAX_KNOWN; k++) order.app[k].id[sizeof order.app[k].id - 1] = 0;
    if (order.app[0].id[0] && known(app_id(9)) < 0) enlist(app_id(9), true); // an order from before there was an assistant
    for (int i = 0; i < APPS; i++) if (known(app_id(ORDER[i])) < 0) enlist(app_id(ORDER[i]), false);
    for (int k = 0; k < MAX_KNOWN; k++) any |= order.app[k].id[0] && order.app[k].id[0] != '#';
    for (int i = 0; i < shelf.n; i++) if (known(app_id(APPS + i)) < 0) { enlist(app_id(APPS + i), !any); any = true; }
    int n = 0;
    nshown = 0;
    memset(slot, HIDDEN, sizeof slot);
    for (int k = 0; k < MAX_KNOWN; k++) {
        int i = order.app[k].id[0] ? with_id(order.app[k].id) : -1;
        if (i < 0) continue;
        row_of[n++] = i;
        if (i == 8) order.app[k].hidden = false; // Settings has to stay
        if (!order.app[k].hidden) slot[i] = nshown++;
    }
}
static void shift_app(int app, int by) // changes places with the neighbour that is shown
{
    int a = known(app_id(app)), b = -1;
    for (int i = 0; i < napps(); i++) if (slot[i] != HIDDEN && slot[app] != HIDDEN && slot[i] == slot[app] + by) b = known(app_id(i));
    if (a < 0 || b < 0) return;
    __typeof__(order.app[0]) t = order.app[a];
    order.app[a] = order.app[b]; order.app[b] = t;
    place_apps();
}
static float slide_most(void) { return MAX(0, (nshown + 2) / 3 - 4) * 1.04f; }
static float icon_y(int i, float p) { return slot[i] == HIDDEN ? 261 : mix(388, 56, p) + slot[i] / 3 * mix(138, 104, p) - S.slide.x * 100 * clampf(p, 0, 1); }
static float icon_x(int i) { return slot[i] == HIDDEN ? SCR_W / 2 : CX[slot[i] % 3]; }
static float icon_size(float p) { return mix(74, 64, clampf(p, 0, 1)); }

/* ---------- times ---------- */
static void clock_text(char *s, size_t n, int h, int m)
{
    if (st.twelve) snprintf(s, n, "%d:%02d", (h + 11) % 12 + 1, m % 100); else snprintf(s, n, "%02d:%02d", h % 100, m % 100);
}

/* ---------- weather ---------- */
static int degrees(float c) { return rnd(ui_fahrenheit ? c * 1.8f + 32 : c); }
static const char *sky_name(int c)
{
    static const struct { uint8_t to; const char *name; } N[] = { { 0, "Clear" }, { 1, "Mostly clear" }, { 2, "Partly cloudy" }, { 3, "Cloudy" }, { 48, "Fog" }, { 55, "Drizzle" },
        { 57, "Freezing drizzle" }, { 61, "Light rain" }, { 63, "Rain" }, { 65, "Heavy rain" }, { 67, "Freezing rain" }, { 71, "Light snow" }, { 73, "Snow" }, { 75, "Heavy snow" },
        { 77, "Snow grains" }, { 82, "Showers" }, { 86, "Snow showers" }, { 95, "Thunderstorm" } };
    for (int i = 0; i < LEN(N); i++) if (c <= N[i].to) return N[i].name;
    return "Storm with hail";
}
static void sky(int id, int code, bool day, float x, float y, int big) // up to three one-colour layers
{
    const uint32_t amber = RGB(255, 200, 90), pale = RGB(226, 232, 255), wet = RGB(120, 200, 255);
    if (code <= 1) { mask(id, (day ? IMG_SKY_SUN : IMG_SKY_MOON) + big, x, y, day ? amber : pale, 1); return; }
    if (code <= 2) mask(id, (day ? IMG_SKY_SUNB : IMG_SKY_MOONB) + big, x, y, day ? amber : pale, 1);
    if (code == 45 || code == 48) { mask(id + 1, IMG_SKY_FOG + big, x, y, WHITE, 1); return; }
    int fall = code <= 3 ? 0 : (code >= 71 && code <= 77) || code == 85 || code == 86 ? IMG_SKY_SNOW : code >= 95 ? IMG_SKY_BOLT : IMG_SKY_RAIN;
    mask(id + 1, IMG_SKY_CLOUD + big, x, y - (fall ? 6 + big * 2 : 0), WHITE, 1);
    if (fall) mask(id + 2, fall + big, x, y, fall == IMG_SKY_BOLT ? amber : fall == IMG_SKY_SNOW ? WHITE : wet, 1);
}
static const char *wind_name(float kmh) { return kmh < 6 ? "Calm" : kmh < 20 ? "Light wind" : kmh < 39 ? "Breezy" : kmh < 62 ? "Windy" : "Stormy"; }
static const char *no_weather(void) // why there is none yet
{
    if (!place.name[0]) return "Choose a town";
    if (net.state == NET_OFF) return "Wi-Fi is off";
    if (net.state == NET_IDLE) return "Needs Wi-Fi";
    if (net.state == NET_JOINING) return "Joining Wi-Fi";
    if (net.state != NET_ON) return "No Wi-Fi";
    return net.weather_failed ? "No answer yet" : "Updating";
}

static void card(int i)
{
    int c = C0 + i * 6;
    switch (i) {
    case 0:
        text(c, "Design review", 24, 34, F26_6, WHITE, 1, 0);
        text(c + 1, "14:30 to 15:15, Studio 2", 24, 66, F21_5, WHITE, .78f, 0);
        text(c + 2, "Tomorrow", 24, 94, F21_6, RGB(255, 196, 140), 1, 0);
        break;
    case 1:
        if (!net.has_weather || !place.name[0]) {
            sky(SKY, 2, true, 58, 57, 0);
            text(c, "Weather", 104, 40, F25_6, WHITE, 1, 0);
            text(c + 1, no_weather(), 104, 72, F21_5, WHITE, .78f, 0);
            break;
        }
        char t[8];
        const weather_t *w = &net.weather;
        sky(SKY, w->code, w->day, 58, 57, 0);
        snprintf(t, sizeof t, "%d\1", degrees(w->temp)); text(c, t, 104, 46, F50_6, WHITE, 1, 0);
        text(c + 1, w->code >= 45 ? sky_name(w->code) : wind_name(w->wind), 104, 86, F21_5, WHITE, .8f, 0);
        snprintf(t, sizeof t, "H %d", degrees(w->high)); text(c + 2, t, 312, 42, F21_6, WHITE, 1, 2);
        snprintf(t, sizeof t, "L %d", degrees(w->low)); text(c + 3, t, 312, 72, F21_5, WHITE, .7f, 2);
        break;
    case 2:
        image(c, IMG_ART_80, 60, 57, 1);
        text(c + 1, "Night Ferry", 114, 36, F25_6, WHITE, 1, 0);
        text(c + 2, "Ona Vale", 114, 64, F21_5, WHITE, .75f, 0);
        rr(c + 3, 116, 86, 196, 6, 3, WHITE, .25f);
        rr(c + 4, 116, 86, 196 * st.song / 212, 6, 3, WHITE, .95f);
        break;
    default:
        for (int k = 0; k < 3; k++) {
            arc(c + k * 2, 60, 57, 36 - k * 12, 4.5f, 1, RING[k].c, .22f);
            arc(c + k * 2 + 1, 60, 57, 36 - k * 12, 4.5f, RING[k].f, RING[k].c, 1);
        }
    }
}
static void slider(int id, int img, float y, float v, int kind)
{
    rr(id, 28, y, 300, 62, 31, WHITE, .14f);
    rr(id + 1, 28, y, 62 + 238 * v, 62, 31, WHITE, .92f);
    image(id + 2, img, 59, y + 31, 1);
    hit(28, y - 4, 300, 70, kind, 0);
}
static void controls(float p)
{
    static const char *const N[3] = { "Wi-Fi", 0, "Sounds" };
    float y = mix(-326, 8, p);
    glass(CTL, 8, y, 352, 320, 54, SMOKE);
    hit(8, y, 352, 320, H_NONE, 0);
    G.x = 6; G.y = rnd(y);
    for (int i = 0; i < 3; i += 2) {
        float x = 108 + i * 70, t = clampf(S.tog[i].x, 0, 1.1f), u = clampf(t, 0, 1), r = 36 + 3 * sinf(PI2 / 2 * u);
        rr(TB0 + i, x - r, 62 - r, r * 2, r * 2, r, WHITE, .14f + .78f * u);
        image(TI0 + i, IMG_WIFI_W + i * 2 + (t > .5f), x, 62, 1);
        text(TL0 + i, N[i], x, 118, F20_6, WHITE, .9f, 1);
        hit(x - 60, 14, 120, 116, H_TOGGLE, i);
    }
    slider(BR, IMG_SUN, 142, st.bri, H_BRIGHT);
    slider(VO, IMG_VOL, 214, st.vol, H_VOLUME);
    char s[40];
    if (env.battery < 0) snprintf(s, sizeof s, "No battery connected");
    else snprintf(s, sizeof s, env.charging ? "%d%% battery, charging" : "%d%% battery", env.battery);
    text(BAT, s, 178, 296, F20_6, WHITE, .8f, 1);
    G.x = G.y = 0;
}

static void view_soon(void);
static void home(void)
{
    float p = clampf(S.sheet.x, 0, 1.2f);
    int hour = st.twelve ? (env.hour + 11) % 12 + 1 : env.hour, first = st.twelve && hour < 10; // "9:41" without a zero in front
    int T[5] = { hour / 10, hour % 10, 10, env.min / 10, env.min % 10 }, w = 0;
    char s[44];
    for (int i = first; i < 5; i++) w += A[FIRST_DIGIT + T[i]].w - 7;
    float x = (SCR_W - w - 7) / 2.f;
    G.a = 1 - ramp(p, .05f, .32f); // gone before the icons fade in, which keeps the busiest frames light
    for (int i = first; i < 5; i++) { digit(DG0 + i, T[i], x, 8); x += A[FIRST_DIGIT + T[i]].w - 7; }
    const char *day = DAY[weekday(env.year, env.month, env.day)], *month = MON[env.month - 1];
    const bool soon = tm.n || tm.on || recording(); // then the date makes room for the time left
    snprintf(s, sizeof s, soon ? "%.3s, %d %.3s" : "%s, %d %s", day, env.day, month);
    text(DATE, s, soon ? 104 : SCR_W / 2, 182, F23_6, WHITE, .92f, 1);
    if (soon) view_soon();
    G.a = 1 - ramp(p, .2f, .6f);
    if (G.a > 0) for (int i = 0; i < 4; i++) {
        float o = (i - S.card.x) * 352, X = 16 + o;
        if (fabsf(o) >= 360) continue;
        glass(CARD0 + i, X, 204, 336, 114, 38, SMOKE);
        G.x = rnd(X); G.y = 204;
        card(i);
        if (i == 1) hit(0, 0, 336, 114, H_APP, 1);
        if (i == 3) {
            text(STEPS, "6,540 steps", 116, 40, F25_6, WHITE, 1, 0);
            text(STEPS + 1, "82% of today\2s goal", 116, 72, F21_5, WHITE, .78f, 0);
        }
        G.x = G.y = 0;
    }
    for (int i = 0; i < 4; i++) {
        float n = 1 - clampf(fabsf(i - S.card.x), 0, 1);
        rr(DOT0 + i, SCR_W / 2 - 34 + i * 18 - n * 5, 325, 8 + n * 10, 7, 3.5f, WHITE, .35f + .6f * n);
    }
    G.a = 1;
    float sx = mix(14, 8, p), sy = mix(338, 8, p), sw = mix(340, 352, p), sh = mix(100, 432, p);
    glass(SHEET, sx, sy, sw, sh, 50, SMOKE);
    hit(sx, sy, sw, sh, H_NONE, 0);
    G.cx0 = sx + 6; G.cy0 = sy + 4; G.cx1 = sx + sw - 6; G.cy1 = sy + sh - 4;
    for (int i = 0; i < napps(); i++) {
        if (slot[i] == HIDDEN) continue;
        int row = slot[i] / 3, late = MIN(row, 3);
        float al = row ? ramp(p, .25f + late * .1f, .6f + late * .12f) : 1;
        float ix = icon_x(i), iy = icon_y(i, p) + (1 - al) * 26;
        if (al <= 0 || iy > SCR_H + 40 || iy < -60) continue;
        if (!(st.app == i && S.app.x > .02f)) app_icon(IC0 + i, i, ix, iy, icon_size(p) * S.press[i].x * (row ? mix(.8f, 1, al) : 1), al);
        text(IL0 + i, app_name(i), ix, iy + mix(56, 46, p), F20_6, WHITE, ramp(p, .55f, .95f) * al, 1);
        hit(ix - 54, iy - (p > .5f ? 38 : 46), 108, p > .5f ? 100 : 92, H_APP, i);
    }
    G.cx0 = G.cy0 = 0; G.cx1 = SCR_W; G.cy1 = SCR_H;
    if (S.ctl.x > 0) controls(clampf(S.ctl.x, 0, 1.15f));
}

static void view_music(void)
{
    image(V0, IMG_ART_144, SCR_W / 2, 150, 1);
    text(V0 + 1, "Night Ferry", SCR_W / 2, 246, F30_7, WHITE, 1, 1);
    text(V0 + 2, "Ona Vale", SCR_W / 2, 280, F22_5, WHITE, .75f, 1);
    rr(V0 + 3, 44, 308, 280, 8, 4, WHITE, .22f);
    rr(V0 + 4, 44, 308, 280 * st.song / 212, 8, 4, WHITE, 1);
    hit(30, 292, 308, 40, H_SEEK, 0);
    image(V0 + 5, IMG_PREV, 92, 370, 1);
    rr(V0 + 6, 148, 334, 72, 72, 36, WHITE, .95f);
    image(V0 + 7, st.play ? IMG_PAUSE : IMG_PLAY, 184, 370, 1);
    image(V0 + 8, IMG_NEXT, 276, 370, 1);
    hit(140, 326, 88, 88, H_PLAY, 0);
    hit(50, 330, 84, 80, H_RESTART, 0);
    hit(234, 330, 84, 80, H_RESTART, 0);
}
static void pill(int id, const char *s, float x, float y, float w, float h, bool strong, int kind, int i)
{
    rr(id, x, y, w, h, h / 2, WHITE, strong ? .92f : .16f);
    text(id + 1, s, x + w / 2, y + h / 2, F21_6, strong ? INK : WHITE, 1, 1);
    hit(x - 5, y - 6, w + 10, h + 12, kind, i);
}
static void view_weather(void)
{
    char s[48];
    const weather_t *w = &net.weather;
    if (!net.has_weather || !place.name[0]) {
        bool lost = net.state != NET_ON && net.state != NET_JOINING;
        sky(SKY + 3, 2, true, SCR_W / 2, 140, 1);
        text(V0, place.name[0] ? place.name : "Real weather", SCR_W / 2, 212, F26_6, WHITE, 1, 1);
        text(V0 + 1, lost ? "This needs a Wi-Fi network." : place.name[0] ? no_weather() : "For which town?", SCR_W / 2, 248, F21_5, WHITE, .8f, 1);
        if (lost) pill(V0 + 2, "Set up Wi-Fi", 94, 290, 180, 50, true, H_WIFI, 0);
        else pill(V0 + 2, place.name[0] ? "Change town" : "Choose a town", 94, 290, 180, 50, !place.name[0], H_PLACE, 0);
        return;
    }
    snprintf(s, sizeof s, "%d\1", degrees(w->temp));
    text(V0, s, 34, 128, F104_6, WHITE, 1, 0);
    hit(24, 76, 190, 104, H_UNIT, 0);
    sky(SKY + 3, w->code, w->day, 290, 118, 1);
    snprintf(s, sizeof s, "H %d  L %d", degrees(w->high), degrees(w->low));
    text(V0 + 1, s, 290, 184, F21_5, WHITE, .85f, 1);
    text(V0 + 2, sky_name(w->code), 36, 194, F23_6, WHITE, 1, 0);
    if (net.age_min >= 60 || net.weather_failed) { char at[12]; clock_text(at, sizeof at, net.weather_hour, net.weather_min); snprintf(s, sizeof s, "%.18s, at %s", place.name, at); }
    else snprintf(s, sizeof s, "%s, \1%c", place.name, ui_fahrenheit ? 'F' : 'C');
    text(V0 + 3, s, 36, 223, F21_5, WHITE, .75f, 0);
    hit(24, 184, 220, 56, H_PLACE, 0);
    int lo = 9999, hi = -9999, peak = 0;
    for (int i = 0; i < w->hours; i++) { if (w->tenths[i] > hi) { hi = w->tenths[i]; peak = i; } lo = MIN(lo, w->tenths[i]); }
    for (int i = 0; i < w->hours; i++) {
        float x = 48 + i * 54, l = 26 + 58.f * (w->tenths[i] - lo) / MAX(hi - lo, 30);
        rr(V0 + 4 + i, x - 9, 366 - l, 18, l, 9, i == peak ? RGB(255, 196, 120) : RGB(120, 200, 255), .95f);
        snprintf(s, sizeof s, "%d\1", degrees(w->tenths[i] / 10.f));
        text(V0 + 10 + i, s, x + 2, 348 - l, F20_6, WHITE, 1, 1);
        if (st.twelve) snprintf(s, sizeof s, "%d%s", (w->hour[i] + 11) % 12 + 1, w->hour[i] % 24 < 12 ? "am" : "pm"); else snprintf(s, sizeof s, "%02d", w->hour[i] % 100);
        text(V0 + 16 + i, s, x, 388, F20_5, WHITE, .7f, 1);
    }
}
static void view_activity(void)
{
    static const char *const N[3] = { "Move", "Stand", "Steps" }, *const V[3] = { "412", "7 h", "6,540" };
    float q = 1 - ramp(S.app.x, .55f, 1), e = 1 - q * q * q;
    for (int i = 0; i < 3; i++) {
        arc(V0 + i * 2, SCR_W / 2, 182, 98 - i * 27, 11, 1, RING[i].c, .2f);
        arc(V0 + i * 2 + 1, SCR_W / 2, 182, 98 - i * 27, 11, RING[i].f * e, RING[i].c, 1);
    }
    for (int i = 0; i < 3; i++) {
        text(V0 + 6 + i, V[i], CX[i], 330, F28_7, RING[i].c, 1, 1);
        text(V0 + 9 + i, N[i], CX[i], 362, F21_5, WHITE, .78f, 1);
    }
}
static void view_lights(void)
{
    static const char *const N[4] = { "Desk", "Shelf", "Hall", "Porch" };
    for (int i = 0; i < 4; i++) {
        float x = 24 + (i % 2) * 164, y = 84 + (i >> 1) * 156, t = clampf(S.lamp[i].x, 0, 1);
        uint32_t ink = t > .5f ? INK : WHITE;
        rr(V0 + i, x, y, 156, 146, 36, RGB(255, rnd(mix(255, 214, t)), rnd(mix(255, 110, t))), mix(.12f, .95f, t));
        image(V0 + 4 + i, t > .5f ? IMG_LAMP_K : IMG_LAMP_W, x + 42, y + 44, 1);
        text(V0 + 8 + i, N[i], x + 22, y + 94, F24_6, ink, 1, 0);
        text(V0 + 12 + i, t > .5f ? "On" : "Off", x + 22, y + 121, F20_5, ink, .75f, 0);
        hit(x, y, 156, 146, H_LAMP, i);
    }
}
static void view_calendar(void)
{
    int first = (weekday(env.year, env.month, 1) + 6) % 7, n = days_in(env.year, env.month);
    char s[4] = "";
    text(V0, MON[env.month - 1], 30, 100, F30_7, WHITE, 1, 0);
    for (int i = 0; i < 7; i++) { s[0] = "MTWTFSS"[i]; text(V0 + 1 + i, s, 46 + i * 46, 136, F20_6, WHITE, .55f, 1); }
    for (int i = 1; i <= n; i++) {
        int c = (first + i - 1) % 7, row = (first + i - 1) / 7;
        float X = 46 + c * 46, Y = 172 + row * (first + n > 35 ? 41 : 47);
        bool today = i == env.day;
        if (today) rr(V0 + 8, X - 19, Y - 19, 38, 38, 19, RGB(232, 66, 50), 1);
        snprintf(s, sizeof s, "%d", i);
        text(V0 + 8 + i, s, X, Y, today ? F22_7 : F22_5, WHITE, c > 4 && !today ? .65f : 1, 1);
    }
}
static void view_level(void)
{
    char s[8] = "Level";
    arc(V0, SCR_W / 2, 216, 126, 2, 1, WHITE, .35f);
    arc(V0 + 1, SCR_W / 2, 216, 46, 1.5f, 1, WHITE, .7f);
    glass(V0 + 2, SCR_W / 2 + S.bubx.x * 86 - 40, 216 + S.buby.x * 86 - 40, 80, 80, 40, 0x9996FAEBu);
    int a = rnd(hypotf(env.tilt[0], env.tilt[1]) * 30);
    if (a) snprintf(s, sizeof s, "%d\1", a);
    text(V0 + 3, s, SCR_W / 2, 376, F30_7, a ? WHITE : RGB(120, 240, 200), 1, 1);
}
static void view_clock(void) // set the time and date
{
    char s[8];
    for (int i = 0; i < 2; i++) {
        float x = i ? 262 : 106;
        rr(V0 + i, x - 50, 74, 100, 48, 24, WHITE, .16f);
        rr(V0 + 2 + i, x - 50, 218, 100, 48, 24, WHITE, .16f);
        text(V0 + 4 + i, "+", x, 97, F30_7, WHITE, 1, 1);
        text(V0 + 6 + i, "-", x, 241, F30_7, WHITE, 1, 1);
        snprintf(s, sizeof s, i || !st.twelve ? "%02d" : "%d", i ? env.min : st.twelve ? (env.hour + 11) % 12 + 1 : env.hour);
        text(V0 + 8 + i, s, x, 171, F68_6, WHITE, 1, 1);
        hit(x - 64, 66, 128, 64, H_UP, i);
        hit(x - 64, 210, 128, 64, H_DN, i);
    }
    text(V0 + 10, ":", SCR_W / 2, 168, F68_6, WHITE, 1, 1);
    if (st.twelve) text(V0 + 20, env.hour < 12 ? "AM" : "PM", SCR_W / 2, 97, F22_6, WHITE, .85f, 1);
    for (int i = 0; i < 3; i++) {
        float x = 28 + i * 108;
        char m[8];
        rr(V0 + 11 + i, x, 288, 96, 46, 23, WHITE, .16f);
        if (i == 1) snprintf(m, sizeof m, "%.3s", MON[env.month - 1]); else snprintf(m, sizeof m, "%d", i ? env.year % 10000 : env.day);
        text(V0 + 14 + i, m, x + 48, 311, F22_6, WHITE, 1, 1);
        hit(x - 4, 280, 104, 62, H_DAY + i, 0);
    }
    text(V0 + 17, "Tap the date to change it", SCR_W / 2, 354, F20_5, WHITE, .75f, 1);
    rr(V0 + 18, 124, 374, 120, 46, 23, WHITE, .92f);
    text(V0 + 19, "Done", SCR_W / 2, 397, F22_6, INK, 1, 1);
    hit(100, 366, 168, 62, H_DONE, 0);
}
/* ---------- keyboard ---------- */
// Floating letters after the keyboard of the comma four: the nearest one is meant, jumps up large and pushes the others
// aside; lifting the finger types it. Neighbours in a row sit at different heights, which puts them a third farther apart.
enum { K_SHIFT = 1, K_DEL, K_SET, K_GO };
enum { KB_LETTERS, KB_DEL, KB_GO }; // what a touch on the keyboard page began on
enum { PIC_AA = 94, PIC_123, PIC_ABC, PIC_MORE, PIC_SPACE, PIC_SHADOW };
#define KEYS 30
#define KEY_TOP 130    // above this a lifted finger types nothing
typedef struct { float x, y; uint8_t c, row, col; } kkey_t;
typedef struct { float x[4], v[4]; bool on; } fly_t; // a letter on its way: middle, size, opacity
EXT_RAM_BSS_ATTR static fly_t fly[3][10];
static struct { uint16_t size; struct { int16_t cx, cy; } l[2]; } key_pic[KEY_PICS];

static bool keys_init(const void *letters)
{
    const uint8_t *p = letters;
    if (memcmp(p, "KEY1", 4)) return false;
    for (int i = 0; i < KEY_PICS; i++) {
        const uint8_t *h = p + 4 + i * 28;
        memcpy(&key_pic[i].size, h, 2);
        for (int j = 0; j < 2; j++) {
            const uint8_t *q = h + 4 + j * 12;
            asset_t *a = &A[FIRST_KEY + i * 2 + j];
            memcpy(&a->w, q, 2); memcpy(&a->h, q + 2, 2);
            memcpy(&key_pic[i].l[j].cx, q + 4, 2); memcpy(&key_pic[i].l[j].cy, q + 6, 2);
            a->a = p + u32(q + 8);
        }
    }
    return true;
}
static void key_picture(int id, int pic, float x, float y, float size, uint32_t c, float al)
{
    uint8_t a = opacity(clampf(al, 0, 1));
    size = MAX(4, rnd(size * 4) * .25f);
    if (!a) return;
    int j = size <= key_pic[pic].size * .53f, t = FIRST_KEY + pic * 2 + j;
    float k = size / (key_pic[pic].size >> j); // screen pixels per picture pixel
    int X = rnd((x + G.x - key_pic[pic].l[j].cx * k / 16) * 4) * 2, Y = rnd((y + G.y - key_pic[pic].l[j].cy * k / 16) * 4) * 2;
    op_t *o = push(id, OP_SCALED, X * .125f, Y * .125f, X * .125f + A[t].w * k, Y * .125f + A[t].h * k);
    colour(o, c, a);
    o->asset = t;
    o->p[0] = X; o->p[1] = Y; o->p[2] = rnd(4096 / k);
}
static int keys(kkey_t *k)
{
    static const char *const R[4][3] = { { "qwertyuiop", "asdfghjkl ", "\1zxcvbnm\3" }, { "QWERTYUIOP", "ASDFGHJKL ", "\1ZXCVBNM\3" }, { "1234567890", "-/:;()$&@\"", "\1~.,?!'#%\3" }, { "1234567890", "`[]{}^*+=_", "\1\\|<>\3" } };
    const char *const *set = R[kb.symbols ? 1 + kb.symbols : kb.shift != SH_OFF];
    int n = 0;
    for (int r = 0; r < 3; r++) for (int i = 0, len = strlen(set[r]); i < len; i++)
        k[n++] = (kkey_t){ 24 + i * 320.f / (len - 1), 190 + r * 94 + (i & 1 ? 16 : -16), set[r][i], r, i };
    return n;
}
enum { KEYS_PASSWORD, KEYS_TOWN, KEYS_SERVER, KEYS_NAME };
static void open_keys(int what)
{
    const bool town = what == KEYS_TOWN;
    memset(&kb, 0, sizeof kb);
    kb.town = town; kb.key = kb.from = kb.part = -1; kb.shift = town || what == KEYS_NAME ? SH_ONCE : SH_OFF;
    if (what == KEYS_SERVER) { kb.server = true; kb.symbols = 1; strcpy(kb.text, ui_server); kb.n = strlen(kb.text); }
    if (what == KEYS_NAME) kb.naming = true;
    kb.fresh = true;
    st.page = P_KEYS;
}
static int key_at(float x, float y)
{
    kkey_t k[KEYS];
    int n = keys(k), best = -1;
    float d = 1e9f;
    if (y < KEY_TOP) return -1; // sliding up and away types nothing
    for (int i = 0; i < n; i++) {
        float e = hypotf(k[i].x - x, k[i].y + 8 - y) - (i == kb.key ? 5 : 0); // fingers land low; and no flicker between two
        if (e < d) { d = e; best = i; }
    }
    return best;
}
static bool keys_ready(void) { return kb.naming ? kb.n > 0 : kb.server ? kb.n > 3 || (!kb.n && ui_server[0]) : kb.n > (kb.town ? 1 : 7); }
static void take_server(const char *s) // only the name or number and the port matter
{
    if (!strncmp(s, "http://", 7)) s += 7;
    snprintf(ui_server, sizeof ui_server, "%.*s", (int)strcspn(s, "/?#"), s);
    talk.state = TALK_IDLE;
}
static void press_key(int c)
{
    int most = kb.naming ? NAME - 1 : kb.town ? 40 : kb.server ? TALK_SERVER - 1 : 63;
    switch (c) {
    case K_SHIFT: if (kb.symbols) kb.symbols = 3 - kb.symbols; else kb.shift = (kb.shift + 1) % 3; break;
    case K_SET: kb.symbols = !kb.symbols; break;
    case K_DEL: if (kb.n) kb.text[--kb.n] = 0; break;
    case K_GO:
        if (kb.naming) { if (kb.n) { memcpy(tm.name, kb.text, NAME); tm.name[NAME - 1] = 0; st.page = P_MAIN; } }
        else if (kb.server) { if (keys_ready()) { take_server(kb.text); st.page = P_MAIN; } }
        else if (kb.town) { if (kb.n < 2) return; net.find = FIND_BUSY; net.ntowns = 0; st.page = P_TOWNS; ask(CMD_FIND, kb.text, 0); }
        else { if (kb.n < 8) return; net.state = NET_JOINING; strcpy(net.ssid, st.joining); st.page = P_NETWORK; ask(CMD_JOIN, st.joining, kb.text); }
        break;
    default:
        if (kb.n >= most || (kb.server && c == ' ')) return;
        kb.text[kb.n++] = c; kb.text[kb.n] = 0;
        if (kb.shift == SH_ONCE) kb.shift = SH_OFF;
        if (kb.town && c == ' ' && kb.shift == SH_OFF) kb.shift = SH_ONCE;
    }
}
static void keys_down(int part, float x, float y, double t)
{
    kkey_t k[KEYS];
    kb.part = part;
    kb.since = t; kb.moved = kb.repeated = false; kb.from = kb.key = -1;
    if (part != KB_LETTERS) return;
    kb.key = key_at(x, y);
    keys(k);
    if (kb.key < 0 || !(k[kb.key].c == K_SET || (k[kb.key].c == K_SHIFT && kb.symbols))) return;
    kb.from = kb.symbols; // the other page opens at once, so the finger can slide on to a character
    press_key(k[kb.key].c);
    kb.key = -1;
    kb.key = key_at(x, y);
}
static void keys_move(int part, float x, float y, float far)
{
    if (far > 14) kb.moved = true;
    if (part == KB_LETTERS && (kb.from < 0 || kb.moved)) kb.key = key_at(x, y);
}
static void keys_up(int part, bool inside)
{
    kkey_t k[KEYS];
    int i = kb.key, from = kb.from;
    kb.key = kb.from = kb.part = -1;
    if (st.page != P_KEYS) return;
    if (part != KB_LETTERS) { if (inside && !kb.repeated) press_key(part == KB_DEL ? K_DEL : K_GO); kb.repeated = false; return; }
    if (from >= 0 && !kb.moved) return; // a tap on 123: its page stays
    if (i < 0 || i >= keys(k)) { if (from >= 0) kb.symbols = from; return; }
    press_key(k[i].c);
    if (from >= 0 && k[i].c >= ' ') kb.symbols = from;
}
static float slope(float v, float a, float b, float p, float q) { return mix(p, q, ramp(v, a, b)); }
static bool keys_step(float dt) // where every letter wants to be, and a step on the way there
{
    if (st.page != P_KEYS) return false;
    kkey_t k[KEYS];
    int n = keys(k), steps = MAX(1, (int)ceilf(dt / .004f));
    const kkey_t *s = kb.key >= 0 && kb.key < n ? &k[kb.key] : 0;
    bool moving = false, used[3][10] = { 0 };
    float h = dt / steps;
    for (int i = 0; i < n; i++) {
        bool word = k[i].c < ' ';
        float to[4] = { k[i].x, k[i].y, word ? 21 : 36, 1 };
        if (s == &k[i]) { to[0] += slope(to[0], 0, SCR_W, 70, -70); to[1] = MAX(to[1] - 112, 64); to[2] = word ? 54 : 104; }
        else if (s) {
            float dx = k[i].x - s->x, dy = k[i].y - s->y, d = hypotf(dx, dy), p = slope(d, 0, 190, 16, 0) / d;
            to[0] += dx * p; to[1] += dy * p; to[2] *= slope(d, 0, 115, 2, 1); to[3] = slope(d, 0, 76, 1, .35f);
        }
        fly_t *f = &fly[k[i].row][k[i].col];
        used[k[i].row][k[i].col] = true;
        if (kb.fresh || !f->on) { memcpy(f->x, to, sizeof to); memset(f->v, 0, sizeof f->v); f->on = true; continue; }
        for (int j = 0; j < 4; j++) {
            if (f->x[j] == to[j] && !f->v[j]) continue;
            for (int q = 0; q < steps; q++) { f->v[j] += ((to[j] - f->x[j]) * 700 - f->v[j] * 44) * h; f->x[j] += f->v[j] * h; }
            float near = j == 3 ? .01f : .1f;
            if (fabsf(f->x[j] - to[j]) < near && fabsf(f->v[j]) < near * 20) { f->x[j] = to[j]; f->v[j] = 0; } else moving = true;
        }
    }
    for (int r = 0; r < 3; r++) for (int c = 0; c < 10; c++) fly[r][c].on &= used[r][c];
    kb.fresh = false;
    return moving;
}
static void draw_key(int id, const kkey_t *k)
{
    const float *f = fly[k->row][k->col].x;
    int pic = k->c == K_SHIFT ? kb.symbols == 1 ? PIC_MORE : kb.symbols ? PIC_123 : PIC_AA : k->c == K_SET ? kb.symbols ? PIC_ABC : PIC_123 : k->c == ' ' ? PIC_SPACE : k->c - 33;
    bool strong = k->c == K_SHIFT && !kb.symbols && kb.shift != SH_OFF;
    if (strong) rr(V0 + 12, f[0] - f[2] * .8f, f[1] - f[2] * .7f, f[2] * 1.6f, f[2] * 1.4f, f[2] * .5f, WHITE, clampf(f[3], 0, 1) * .92f);
    key_picture(id, pic, f[0], f[1], f[2], strong ? INK : WHITE, f[3]);
    if (strong && kb.shift == SH_LOCK) rr(V0 + 13, f[0] - f[2] * .4f, f[1] + f[2] * .45f, f[2] * .8f, 2, 1, INK, clampf(f[3], 0, 1));
}
static void view_keys(void)
{
    kkey_t k[KEYS];
    int n = keys(k);
    char s[72];
    bool ready = keys_ready();
    char next[2] = { kb.key >= 0 && kb.key < n && k[kb.key].c > ' ' ? k[kb.key].c : 0 }; // what lifting the finger would add
    rr(V0, 14, 78, 194, 46, 23, 0, .35f);
    const char *t = kb.text; // the end stays in view
    int w = next[0] ? glyph(&font[F23_5], next[0])->adv >> 8 : 0;
    for (int i = kb.n - 1; i >= 0; i--) { w += (glyph(&font[F23_5], kb.text[i])->adv + 255) >> 8; if (w > 156 || kb.n - i > 42) { t = kb.text + i + 1; break; } }
    char part[44];
    snprintf(part, sizeof part, "%.43s", t);
    float end = 32;
    if (kb.n) { int a = text_asset(part, F23_5); text(V0 + 1, part, 30, 101, F23_5, WHITE, 1, 0); if (a >= 0) end = 30 + A[a].w - 2; }
    else if (!next[0]) text(V0 + 1, kb.naming ? "Name" : kb.server ? "Address" : kb.town ? "Town or city" : "Password", 36, 101, F23_5, WHITE, .45f, 0);
    if (next[0]) { int a = text_asset(next, F23_5); text(V0 + 4, next, end - 2, 101, F23_5, WHITE, .5f, 0); if (a >= 0) end += A[a].w - 4; }
    rr(V0 + 2, end + 1, 90, 2, 23, 1, RGB(120, 200, 255), 1);
    if (kb.naming) snprintf(s, sizeof s, "Up to %d characters", NAME - 1);
    else if (kb.server) snprintf(s, sizeof s, ui_anywhere && !strcmp(kb.text, ui_server) ? "Works away from home, too" : "Like 192.168.1.20");
    else if (kb.town) snprintf(s, sizeof s, "Add a state like this: Austin, TX");
    else if (ready) { plain_text(s, st.joining, 34); }
    else snprintf(s, sizeof s, "At least 8 characters");
    text(V0 + 3, s, SCR_W / 2, 140, F20_5, WHITE, kb.key >= 0 ? .25f : .7f, 1);
    rr(V0 + 5, 212, 78, 56, 46, 16, WHITE, kb.part == KB_DEL ? .45f : .16f);
    text(V0 + 6, "Del", 240, 101, F20_6, WHITE, kb.n ? 1 : .45f, 1);
    rr(V0 + 7, 272, 78, 82, 46, 16, WHITE, ready ? .92f : .1f);
    text(V0 + 8, kb.server ? "Save" : kb.town ? "Search" : "Join", 313, 101, F20_6, ready ? INK : WHITE, ready ? 1 : .45f, 1);
    for (int i = 0; i < n; i++) if (i != kb.key) draw_key(V0 + 20 + k[i].row * 10 + k[i].col, &k[i]);
    if (kb.key >= 0 && kb.key < n) { // on top, on a soft shadow
        const kkey_t *b = &k[kb.key];
        const float *f = fly[b->row][b->col].x;
        key_picture(V0 + 10, PIC_SHADOW, f[0], f[1], b->c < ' ' ? f[2] * 3 : f[2] * 1.7f, 0, .88f);
        draw_key(V0 + 20 + b->row * 10 + b->col, b);
    }
    hit(0, KEY_TOP, SCR_W, 294, H_KEY, KB_LETTERS);
    hit(208, 72, 62, 58, H_KEY, KB_DEL);
    hit(270, 72, 98, 58, H_KEY, KB_GO);
}

/* ---------- Wi-Fi and towns ---------- */
static bool same_net(const char *ssid) { return net.ssid[0] && !strcmp(net.ssid, ssid); }
static ap_t *saved_net(const char *ssid)
{
    for (int i = 0; i < net.naps; i++) if (net.ap[i].saved && !strcmp(net.ap[i].ssid, ssid)) return &net.ap[i];
    return 0;
}
static const char *net_words(void)
{
    switch (net.state) {
    case NET_OFF: return "Wi-Fi is off";
    case NET_JOINING: return "Connecting";
    case NET_ON: return "Connected";
    case NET_BAD_PASSWORD: return "That password didn\2t work";
    case NET_NOT_FOUND: return "Not in range";
    case NET_FAILED: return "Couldn\2t connect";
    }
    return "Not connected";
}
static void view_wifi(void)
{
    char s[40];
    int from = st.list_from < net.naps ? st.list_from : 0, n = MIN(5, net.naps - from);
    if (net.state == NET_OFF) {
        text(V0, "Wi-Fi is off", SCR_W / 2, 190, F24_6, WHITE, 1, 1);
        pill(V0 + 1, "Turn on", 114, 230, 140, 50, true, H_TOGGLE, 0);
        return;
    }
    text(V0, net.scanning ? "Looking for networks" : n ? "Tap your network" : "No networks found", 30, 92, F21_5, WHITE, .8f, 0);
    for (int i = 0; i < n; i++) {
        const ap_t *a = &net.ap[from + i];
        float y = 112 + i * 52;
        bool on = same_net(a->ssid), strong = on && net.state == NET_ON;
        uint32_t ink = strong ? INK : WHITE;
        const bool here = a->rssi;
        int id = V0 + 4 + i * 8, bars = !here ? 0 : a->rssi > -60 ? 4 : a->rssi > -70 ? 3 : a->rssi > -80 ? 2 : 1;
        rr(id, 16, y, 336, 46, 20, WHITE, strong ? .92f : .15f);
        plain_text(s, a->ssid, a->open || a->saved ? 18 : 22);
        text(id + 1, s, 34, y + 23, F22_6, ink, here ? 1 : .6f, 0);
        if (a->open || a->saved) text(id + 2, a->saved ? "Saved" : "Open", 300, y + 23, F20_5, ink, .65f, 2);
        for (int k = 0; k < 4; k++) rr(id + 3 + k, 310 + k * 7, y + 30 - k * 5, 5, 6 + k * 5, 2, ink, k < bars ? 1 : .25f);
        hit(10, y - 3, 348, 52, H_AP, from + i);
    }
    if (!n && !net.scanning) text(V0 + 1, "Only 2.4 GHz networks work here.", SCR_W / 2, 200, F21_5, WHITE, .8f, 1);
    pill(V0 + 50, "Search again", 22, 380, 180, 42, false, H_SCAN, 0);
    if (net.naps > 5) pill(V0 + 52, "More", 226, 380, 120, 42, false, H_MORE, 0);
}
static void view_network(void)
{
    char s[40];
    bool on = same_net(st.joining);
    int state = on ? net.state : NET_IDLE;
    plain_text(s, st.joining, 24);
    text(V0, s, SCR_W / 2, 130, F26_6, WHITE, 1, 1);
    text(V0 + 1, on ? net_words() : "Not connected", SCR_W / 2, 168, F22_5, state == NET_ON ? RGB(120, 240, 200) : state >= NET_BAD_PASSWORD ? RGB(255, 170, 120) : WHITE, .9f, 1);
    if (state == NET_ON && !place.name[0]) pill(V0 + 2, "Choose your town", 74, 216, 220, 52, true, H_PLACE, 0);
    else if (state == NET_ON) pill(V0 + 2, "Done", 114, 216, 140, 52, true, H_BACK, 0);
    else if (state != NET_JOINING) pill(V0 + 2, state == NET_IDLE ? "Connect" : "Try again", 104, 216, 160, 52, true, H_JOIN, 0);
    if ((on || saved_net(st.joining)) && net.state != NET_OFF) pill(V0 + 4, "Forget this network", 64, 296, 240, 50, false, H_FORGET, 0);
}
static void view_towns(void)
{
    if (net.find == FIND_BUSY || net.find == FIND_FAILED || !net.ntowns) {
        bool busy = net.find == FIND_BUSY;
        text(V0, busy ? "Searching" : net.find == FIND_FAILED ? net.state == NET_ON ? "The search didn\2t answer" : "No Wi-Fi connection" : "No town found", SCR_W / 2, 180, F24_6, WHITE, 1, 1);
        if (!busy) pill(V0 + 1, "Search again", 94, 226, 180, 50, true, H_PLACE, 0);
    } else for (int i = 0; i < net.ntowns; i++) {
        float y = 78 + i * 64;
        rr(V0 + 4 + i * 3, 16, y, 336, 58, 20, WHITE, .15f);
        text(V0 + 5 + i * 3, net.town[i].name, 34, y + 20, F22_6, WHITE, 1, 0);
        text(V0 + 6 + i * 3, net.town[i].area, 34, y + 43, F20_5, WHITE, .72f, 0);
        hit(10, y - 3, 348, 64, H_TOWN, i);
    }
    text(V0 + 3, "Weather data by Open-Meteo.com", SCR_W / 2, 412, F20_5, WHITE, .6f, 1);
}
/* ---------- settings: pages that scroll ---------- */
static struct { float at[PAGES + 3], most, low, top; int page; bool back; } sc = { .page = -1 }; // most: how far the page can go, in 100 px. low: where a finger no longer scrolls. top: where it begins. The assistant's text, the laps and the recordings are the last pages
void (*ui_system)(int what);
void (*ui_clear)(const char *id);
static const int DIM[4] = { 15, 30, 60, 0 }, OFF[4] = { 60, 120, 300, 600 }, OFF_USB[4] = { 120, 600, 3600, 0 };
static const uint32_t MINT = RGB(120, 240, 200), PEACH = RGB(255, 170, 120);
static void turn_page(void) // going back finds the page where it was left
{
    int page = st.app == 8 ? st.page : st.app == 9 && !st.page ? PAGES : st.app == 2 && st.page ? st.page : st.app == 2 && tm.watch ? PAGES + 1 : st.app == 5 && !st.page ? PAGES + 2 : -1;
    if (page == sc.page) return;
    if (sc.page >= 0) sc.at[sc.page] = S.scroll.x;
    S.scroll.x = S.scroll.t = page >= 0 && sc.back ? sc.at[page] : 0;
    S.scroll.v = 0; S.scroll.held = false;
    sc.page = page; sc.back = false; sc.most = 0;
}
static void scroll_from(float top)
{
    sc.top = top;
    G.cy0 = MAX(G.cy0, top + G.y);
    G.y = rnd(G.y - S.scroll.x * 100);
}
static void scroll_begin(void) { scroll_from(70); }
static void scroll_end_at(float bottom, float end) // of the last thing on the page, as if it were not scrolled; and of what can be seen
{
    sc.most = MAX(0, bottom - end) / 100; sc.low = end - 12;
    if (!S.scroll.held) S.scroll.t = clampf(S.scroll.t, 0, sc.most);
    if (sc.most <= 0) return;
    float all = bottom - sc.top, see = end - sc.top, h = MAX(24, see * see / all), y = sc.top + 8 + (see - 16 - h) * clampf(S.scroll.x / sc.most, 0, 1);
    G.y += rnd(S.scroll.x * 100);
    rr(V0 + 139, 357, y, 3, h, 1.5f, WHITE, .3f);
}
static void scroll_end(float bottom) { scroll_end_at(bottom, 416); }
static bool seen(float y, float h) { return y + G.y < SCR_H && y + h + G.y > 60; }
static void row(int id, float y, const char *label, const char *value, int kind, int i) // takes four ids. kind H_NONE: only tells something
{
    if (!seen(y, 52)) return;
    rr(id, 16, y, 336, 52, 20, WHITE, kind ? .15f : .08f);
    text(id + 1, label, 34, y + 26, F22_6, WHITE, 1, 0);
    if (value) text(id + 2, value, kind ? 316 : 334, y + 26, F21_5, WHITE, .72f, 2);
    if (!kind) return;
    text(id + 3, ">", 336, y + 25, F21_6, WHITE, .45f, 2);
    hit(10, y - 3, 348, 58, kind, i);
}
enum { SW_RAISE, SW_SOUND, SW_DAILY, SW_SPEED, SW_SHOW };
static void toggle(int id, float y, const char *label, int which, bool on, int kind, int i) // takes four ids
{
    spring_t *s = &S.sw[which];
    s->t = on;
    if (!seen(y, 52)) { s->x = on; s->v = 0; return; }
    float t = clampf(s->x, 0, 1);
    rr(id, 16, y, 336, 52, 20, WHITE, .15f);
    text(id + 1, label, 34, y + 26, F22_6, WHITE, 1, 0);
    rr(id + 2, 280, y + 10, 58, 32, 16, RGB(rnd(mix(255, 120, t)), rnd(mix(255, 240, t)), rnd(mix(255, 200, t))), mix(.2f, .92f, t));
    rr(id + 3, 284 + 26 * t, y + 14, 24, 24, 12, t > .5f ? INK : WHITE, 1);
    hit(10, y - 3, 348, 58, kind, i);
}
static void choice(int id, float y, const char *label, const char *const *name, int n, int now, int kind) // takes 2 + 2n ids
{
    if (!seen(y, 96)) return;
    float w = 320.f / n;
    rr(id, 16, y, 336, 96, 24, WHITE, .15f);
    text(id + 1, label, 34, y + 25, F22_6, WHITE, 1, 0);
    for (int i = 0; i < n; i++) {
        float x = 24 + i * w;
        rr(id + 2 + i * 2, x + 2, y + 46, w - 4, 42, 18, WHITE, i == now ? .92f : .1f);
        text(id + 3 + i * 2, name[i], x + w / 2, y + 67, F21_6, i == now ? INK : WHITE, 1, 1);
        hit(x, y + 40, w, 56, kind, i);
    }
}
static const char *volume_name(char *s, size_t n) { if (st.on >> 2 & 1) snprintf(s, n, "%d%%", rnd(st.vol * 100)); else snprintf(s, n, "Off"); return s; }
static bool update_waits(void) { return net.update.release.version > env.version && net.update.state != UP_READY; }

static void view_settings(void)
{
    char s[44];
    scroll_begin();
    for (int i = 0; i < 3; i++) {
        float x = 28 + i * 106;
        if (seen(80, 150)) image(V0 + 21 + i, IMG_THUMB + i, x + 50, 148, 1);
        if (st.wall == i) rr(V0 + 24, x + 36, 218, 28, 7, 3.5f, WHITE, 1);
        hit(x, 84, 100, 150, H_WALL, i);
    }
    if (seen(242, 62)) slider(SB, IMG_SUN, 242, st.bri, H_BRIGHT);
    float y = 318;
    if (net.state == NET_ON || net.state == NET_JOINING) plain_text(s, net.ssid, 17); else snprintf(s, sizeof s, "%s", net.state == NET_OFF ? "Off" : "Not connected");
    row(V0 + 30, y, "Wi-Fi", s, H_WIFI, 0); y += 58;
    if (update_waits()) { snprintf(s, sizeof s, "Version %s is out", net.update.release.name); row(V0 + 34, y, "Updates", s, H_PAGE, P_UPDATE); y += 58; } // moves up while there is news
    row(V0 + 38, y, "Screen", ui_settings().raise ? "Raise to wake" : 0, H_PAGE, P_SCREEN); y += 58;
    row(V0 + 42, y, "Sound", volume_name(s, sizeof s), H_PAGE, P_SOUND); y += 58;
    clock_text(s, sizeof s, env.hour, env.min);
    row(V0 + 46, y, "Date and time", s, H_PAGE, P_TIME); y += 58;
    snprintf(s, sizeof s, "%d", napps());
    row(V0 + 50, y, "Apps", s, H_PAGE, P_APPS); y += 58;
    if (shelf.state == CARD_READY && shelf.size_mb >= 1000) snprintf(s, sizeof s, "%d GB", (shelf.size_mb + 500) / 1000); else snprintf(s, sizeof s, "%s", shelf.state == CARD_READY ? "In" : shelf.state == CARD_NONE ? "None" : "Can\2t be read");
    row(V0 + 54, y, "Memory card", s, H_CARD, 0); y += 58;
    if (!update_waits()) { row(V0 + 34, y, "Updates", net.update.state == UP_READY ? "Restarting" : 0, H_PAGE, P_UPDATE); y += 58; }
    snprintf(s, sizeof s, "%.20s", ui_server[0] ? ui_server : "No server yet");
    row(V0 + 62, y, "Assistant", s, H_SERVER, 0); y += 58;
    row(V0 + 58, y, "About", 0, H_PAGE, P_ABOUT); y += 58;
    scroll_end(y);
}
static void view_screen(void)
{
    static const char *const D[4] = { "15 s", "30 s", "1 min", "Never" }, *const B[4] = { "1 min", "2 min", "5 min", "10 min" }, *const U[4] = { "2 min", "10 min", "1 hour", "Never" };
    scroll_begin();
    toggle(V0, 78, "Raise to wake", SW_RAISE, st.raise, H_RAISE, 0);
    choice(V0 + 4, 138, "Dim after", D, 4, st.dim, H_DIM);
    choice(V0 + 14, 242, "Turn off on battery after", B, 4, st.off, H_OFF);
    choice(V0 + 24, 346, "Turn off on USB after", U, 4, st.off_usb, H_OFF_USB);
    text(V0 + 34, "The time counts from the last touch.", SCR_W / 2, 464, F20_5, WHITE, .7f, 1);
    scroll_end(482);
}
static void view_sound(void)
{
    toggle(V0, 84, "Sounds", SW_SOUND, st.on >> 2 & 1, H_TOGGLE, 2);
    slider(V0 + 4, IMG_VOL, 156, st.vol, H_VOLUME);
    pill(V0 + 7, "Play a test sound", 74, 248, 220, 52, st.on >> 2 & 1, H_TEST, 0);
    if (!(st.on >> 2 & 1)) text(V0 + 9, "Turn sounds on to hear it.", SCR_W / 2, 326, F21_5, WHITE, .8f, 1);
}
static void view_time(void)
{
    static const char *const H[2] = { "24-hour", "12-hour" }, *const T[2] = { "\1C", "\1F" };
    scroll_begin();
    choice(V0, 78, "Clock", H, 2, st.twelve, H_TWELVE);
    choice(V0 + 6, 182, "Temperature", T, 2, ui_fahrenheit, H_DEGREES);
    row(V0 + 12, 286, "Time zone", zone_name(st.zone), H_PAGE, P_ZONE);
    row(V0 + 16, 344, "Set the clock", 0, H_CLOCK, 0);
    text(V0 + 20, st.zone ? "Daylight saving is included." : place.name[0] ? "It follows the weather\2s town." : "Automatic needs a weather town.", SCR_W / 2, 418, F20_5, WHITE, .7f, 1);
    text(V0 + 21, "With Wi-Fi the clock sets itself.", SCR_W / 2, 442, F20_5, WHITE, .7f, 1);
    scroll_end(462);
}
static void view_zone(void)
{
    scroll_begin();
    for (int i = 0; i <= zone_count(); i++) {
        int id = i ? zone_id(i - 1) : 0;
        float y = 78 + i * 52;
        if (!seen(y, 46)) continue;
        rr(V0 + i * 2, 16, y, 336, 46, 20, WHITE, id == st.zone ? .92f : .15f);
        text(V0 + i * 2 + 1, zone_name(id), 34, y + 23, F22_6, id == st.zone ? INK : WHITE, 1, 0);
        hit(10, y - 3, 348, 52, H_ZONE, id);
    }
    scroll_end(78 + (zone_count() + 1) * 52);
}
static void view_apps(void)
{
    scroll_begin();
    for (int k = 0; k < napps(); k++) {
        int i = row_of[k];
        float y = 78 + k * 58;
        if (!seen(y, 52)) continue;
        bool off = slot[i] == HIDDEN;
        int id = V0 + k * 5;
        rr(id, 16, y, 336, 52, 20, WHITE, off ? .06f : .15f);
        app_icon(id + 1, i, 46, y + 26, 40, off ? .45f : 1);
        text(id + 2, app_name(i), 78, y + 26, F22_6, WHITE, off ? .5f : 1, 0);
        text(id + 3, off ? "Hidden" : slot[i] < 3 ? "Home" : "", 316, y + 26, F21_5, WHITE, .72f, 2);
        text(id + 4, ">", 336, y + 25, F21_6, WHITE, .45f, 2);
        hit(10, y - 3, 348, 58, H_ARRANGE, i);
    }
    scroll_end(78 + napps() * 58);
}
static void view_app(void) // one of them
{
    char s[44];
    const int i = st.which;
    if (i >= napps()) { text(V0, "It is no longer on the card.", SCR_W / 2, 200, F21_5, WHITE, .8f, 1); return; }
    const bool off = slot[i] == HIDDEN, own = i < APPS;
    scroll_begin();
    app_icon(V0, i, 62, 116, 64, 1);
    text(V0 + 1, app_name(i), 110, 102, F26_6, WHITE, 1, 0);
    if (own) snprintf(s, sizeof s, "Part of the launcher"); else snprintf(s, sizeof s, "Version %u, %u KB", (unsigned)shelf.app[i - APPS].version, (unsigned)(shelf.app[i - APPS].size >> 10));
    text(V0 + 2, s, 110, 132, F21_5, WHITE, .75f, 0);
    float y = 166;
    if (i != 8) { toggle(V0 + 3, y, "Show this app", SW_SHOW, !off, H_SHOW, 0); y += 64; }
    if (!off) {
        pill(V0 + 7, "Move up", 22, y, 156, 50, false, H_SHIFT, -1);
        pill(V0 + 9, "Move down", 190, y, 156, 50, false, H_SHIFT, 1);
        snprintf(s, sizeof s, slot[i] < 3 ? "Place %d of %d, on the home screen" : "Place %d of %d", slot[i] + 1, nshown);
        text(V0 + 11, s, SCR_W / 2, y + 70, F20_5, WHITE, .75f, 1);
        y += 94;
    }
    if (!own) { pill(V0 + 12, st.cleared ? "Cleared" : st.asked ? "Tap again to clear it" : "Clear its saved data", 64, y, 240, 50, st.asked && !st.cleared, H_CLEAR, 0); y += 58; }
    scroll_end(y);
}
static void look_now(void) { net.update.state = UP_LOOKING; ask(CMD_LOOK, 0, 0); }
static void view_update(void)
{
    const update_t *u = &net.update;
    const release_t *r = &u->release;
    const bool newer = r->version > env.version, weak = !env.usb && env.battery >= 0 && env.battery < 30;
    char s[44];
    snprintf(s, sizeof s, "This is version %s", env.name);
    if (u->state == UP_LOADING || u->state == UP_READY) {
        snprintf(s, sizeof s, u->state == UP_READY ? "Version %s is in" : "Installing version %s", r->name);
        text(V0, s, SCR_W / 2, 132, F26_6, WHITE, 1, 1);
        rr(V0 + 1, 44, 182, 280, 12, 6, WHITE, .2f);
        rr(V0 + 2, 44, 182, MAX(12, 2.8f * u->percent), 12, 6, MINT, 1);
        snprintf(s, sizeof s, "%d%%", u->percent);
        text(V0 + 3, u->state == UP_READY ? "Restarting" : s, SCR_W / 2, 224, F22_6, WHITE, 1, 1);
        text(V0 + 4, "This takes a few minutes.", SCR_W / 2, 268, F21_5, WHITE, .8f, 1);
        text(V0 + 5, "The screen may stutter meanwhile.", SCR_W / 2, 296, F21_5, WHITE, .8f, 1);
        if (u->state == UP_LOADING) pill(V0 + 6, "Stop", 124, 338, 120, 48, false, H_STOP, 0);
        return;
    }
    scroll_begin();
    text(V0, s, SCR_W / 2, 104, F26_6, WHITE, 1, 1);
    const char *t = 0;
    if (u->state == UP_LOOKING) t = "Looking for a newer one";
    else if (u->state == UP_FAILED) t = u->why;
    else if (net.state != NET_ON) t = "Looking for updates needs Wi-Fi.";
    else if (newer) { snprintf(s, sizeof s, "Version %s is out", r->name); t = s; }
    else if (u->state == UP_LATEST) t = "It is the newest there is.";
    if (t) text(V0 + 1, t, SCR_W / 2, 138, F21_5, u->state == UP_FAILED ? PEACH : newer ? MINT : WHITE, .9f, 1);
    float y = 164;
    if (newer) for (int i = 0; i < NOTES; i++) if (r->note[i][0]) { text(V0 + 2 + i, r->note[i], SCR_W / 2, y + 10, F20_5, WHITE, .8f, 1); y += 27; }
    y += 8;
    if (net.state != NET_ON) { pill(V0 + 6, "Set up Wi-Fi", 94, y, 180, 50, true, H_WIFI, 0); y += 66; }
    else if (newer && weak) { text(V0 + 8, "Plug it in or charge it to 30% first.", SCR_W / 2, y + 16, F20_5, PEACH, 1, 1); y += 44; }
    else if (newer) { snprintf(s, sizeof s, u->state == UP_FAILED ? "Try again" : "Install version %s", r->name); pill(V0 + 6, s, 74, y, 220, 52, true, H_UPDATE, 0); y += 66; }
    else if (u->state != UP_LOOKING) { pill(V0 + 6, "Look now", 104, y, 160, 50, true, H_CHECK, 0); y += 66; }
    toggle(V0 + 10, y, "Look once a day", SW_DAILY, st.look, H_DAILY, 0); y += 62;
    text(V0 + 14, "gerrylum/gerry-launcher, GitHub", SCR_W / 2, y + 12, F20_5, WHITE, .6f, 1);
    scroll_end(y + 26);
}
static void view_about(void)
{
    char s[44];
    scroll_begin();
    snprintf(s, sizeof s, "Version %s", env.name);
    row(V0, 78, "Launcher", s, H_NONE, 0);
    if (env.battery < 0) snprintf(s, sizeof s, "None"); else snprintf(s, sizeof s, env.charging ? "%d%%, charging" : "%d%%", env.battery);
    row(V0 + 4, 136, "Battery", s, H_NONE, 0);
    if (shelf.state != CARD_READY) snprintf(s, sizeof s, "None");
    else if (env.card_free < 0) snprintf(s, sizeof s, "%.1f GB", shelf.size_mb / 1000.);
    else snprintf(s, sizeof s, "%.1f of %.1f GB free", env.card_free / 1000., shelf.size_mb / 1000.);
    row(V0 + 8, 194, "Card", s, H_NONE, 0);
    toggle(V0 + 12, 252, "Speed display", SW_SPEED, env.speed, H_SYSTEM, SYS_SPEED);
    pill(V0 + 16, "Restart", 22, 318, 156, 50, false, H_SYSTEM, SYS_RESTART);
    pill(V0 + 18, "Factory reset", 190, 318, 156, 50, false, H_PAGE, P_ERASE);
    scroll_end(376);
}
static void view_erase(void)
{
    text(V0, "Forget everything?", SCR_W / 2, 116, F26_6, WHITE, 1, 1);
    text(V0 + 1, "Wi-Fi and its password, the town,", SCR_W / 2, 162, F21_5, WHITE, .85f, 1);
    text(V0 + 2, "all settings and what apps saved", SCR_W / 2, 190, F21_5, WHITE, .85f, 1);
    text(V0 + 3, "are erased from the board.", SCR_W / 2, 218, F21_5, WHITE, .85f, 1);
    text(V0 + 4, "The memory card stays as it is.", SCR_W / 2, 254, F21_5, WHITE, .85f, 1);
    rr(V0 + 5, 64, 296, 240, 54, 27, RGB(232, 66, 50), 1);
    text(V0 + 6, "Erase and restart", SCR_W / 2, 323, F22_6, WHITE, 1, 1);
    hit(58, 290, 252, 66, H_SYSTEM, SYS_ERASE);
    pill(V0 + 7, "Keep everything", 84, 366, 200, 46, false, H_BACK, 0);
}
static void no_card(void)
{
        bool none = shelf.state != CARD_UNREADABLE;
        text(V0, none ? "No memory card" : "This card can\2t be read", SCR_W / 2, 160, F24_6, WHITE, 1, 1);
        text(V0 + 1, none ? "Push one in until it clicks." : "Format it as FAT32.", SCR_W / 2, 196, F21_5, WHITE, .8f, 1);
        pill(V0 + 70, "Look again", 94, 372, 180, 46, false, H_LOOK, 0);
}
static void view_card(void) // the memory card and what is on it
{
    char s[72];
    if (shelf.state != CARD_READY) { no_card(); return; }
    scroll_begin();
    int n = shelf.n + shelf.more;
    if (shelf.size_mb >= 1000) snprintf(s, sizeof s, "%d GB card, %d app%s", (shelf.size_mb + 500) / 1000, n, n == 1 ? "" : "s");
    else snprintf(s, sizeof s, "%d MB card, %d app%s", shelf.size_mb, n, n == 1 ? "" : "s");
    text(V0, s, 30, 98, F22_6, WHITE, 1, 0);
    float y = 122;
    for (int i = 0; i < shelf.n; i++, y += 58) { snprintf(s, sizeof s, "Version %u", (unsigned)shelf.app[i].version); row(V0 + 2 + i * 4, y, shelf.app[i].name, s, H_NONE, 0); }
    for (int i = 0; i < shelf.nbad; i++, y += 54) {
        text(V0 + 56 + i * 2, shelf.bad[i].file, 30, y + 14, F20_6, PEACH, 1, 0);
        text(V0 + 57 + i * 2, shelf.bad[i].why, 30, y + 37, F20_5, WHITE, .8f, 0);
    }
    if (shelf.more) { snprintf(s, sizeof s, "No room to show %d more", shelf.more); text(V0 + 66, s, 30, y + 14, F20_5, WHITE, .8f, 0); y += 34; }
    if (!shelf.n && !shelf.nbad) {
        text(V0 + 67, "Copy apps into a folder named", SCR_W / 2, 200, F21_5, WHITE, .8f, 1);
        text(V0 + 68, "\"apps\" on this card.", SCR_W / 2, 228, F21_5, WHITE, .8f, 1);
        y = 260;
    }
    pill(V0 + 70, "Look again", 94, y + 8, 180, 46, false, H_LOOK, 0);
    scroll_end(y + 62);
}
/* ---------- the assistant ---------- */
typedef struct { short from, n; } line_t;
static int wrap(const char *s, int fi, int width, line_t *l, int most) // into lines, at spaces if possible
{
    int n = 0;
    for (int i = 0; s[i] && n < most;) {
        int w = 0, j = i, space = -1;
        for (; s[j] && j - i < 43; j++) {
            if (s[j] == ' ') space = j;
            w += glyph(&font[fi], s[j])->adv;
            if (w > width * 256) break;
        }
        if (s[j] && space > i) j = space;
        if (j == i) j++;
        l[n++] = (line_t){ i, j - i };
        for (i = j; s[i] == ' '; i++) {}
    }
    return n;
}
static void tape_to(int what, const char *file, int ms);
static void talk_to(int what) // talk.c follows in a moment
{
    if (what == ASK_START || what == ASK_REPLAY) if (recording()) tape_to(TAPE_STOP, "", 0); // there is one microphone
    if (what == ASK_START) { talk.state = TALK_JOINING; talk.heard[0] = talk.said[0] = 0; talk.now = 0; }
    if (what == ASK_SEND) talk.state = TALK_THINKING;
    if (what == ASK_STOP) talk.state = TALK_IDLE;
    talk.level = 0;
    if (ui_talk) ui_talk(what);
}
bool ui_talking(void) { return talk.state >= TALK_JOINING && talk.state <= TALK_SPEAKING; }
static void talk_step(void) // closing the app ends the conversation
{
    static bool was;
    bool here = st.app == 9 && S.app.t == 1 && !st.page;
    if (was && !here) { if (ui_talking()) talk.state = TALK_IDLE; if (ui_talk) ui_talk(ASK_LEAVE); }
    was = here;
}
enum { TALK_LINES = 60, TALK_END = 312 };
static void talk_text(void)
{
    static line_t q[10], a[TALK_LINES - 10];
    static int spoken = -1;
    char s[44];
    int nq = wrap(talk.heard, F21_5, 296, q, LEN(q)), na = wrap(talk.said, F23_5, 300, a, LEN(a));
    float y = 92, at = 0;
    G.cy1 = MIN(G.cy1, TALK_END + G.y);
    scroll_begin();
    for (int i = 0; i < nq; i++, y += 27) if (seen(y - 14, 28)) { snprintf(s, sizeof s, "%.*s", q[i].n, talk.heard + q[i].from); text(V0 + 40 + i, s, 28, y, F21_5, WHITE, .62f, 0); }
    y += nq ? 12 : 0;
    for (int i = 0; i < na; i++, y += 30) {
        if (a[i].from <= talk.now) at = y;
        if (seen(y - 15, 30)) { snprintf(s, sizeof s, "%.*s", a[i].n, talk.said + a[i].from); text(V0 + 50 + i, s, 28, y, F23_5, WHITE, 1, 0); }
    }
    scroll_end_at(y - 6, TALK_END);
    if (!S.scroll.held && spoken != talk.now) { spoken = talk.now; S.scroll.t = clampf((at - 122) / 100, 0, sc.most); } // to the sentence that is being spoken
}
static void view_talk(void)
{
    static float loud;
    const int state = talk.state;
    if (!ui_server[0] || (net.state != NET_ON && net.state != NET_JOINING && !ui_talking())) {
        bool lost = net.state != NET_ON && net.state != NET_JOINING;
        app_icon(V0, 9, SCR_W / 2, 142, 74, 1);
        text(V0 + 1, lost ? "This needs a Wi-Fi network." : "Where is your voice server?", SCR_W / 2, 214, F24_6, WHITE, 1, 1);
        text(V0 + 2, lost ? "Your voice server is reached with it." : "It listens, thinks and speaks.", SCR_W / 2, 248, F21_5, WHITE, .8f, 1);
        if (lost) pill(V0 + 3, "Set up Wi-Fi", 94, 290, 180, 50, true, H_WIFI, 0);
        else pill(V0 + 3, "Set its address", 84, 290, 200, 50, true, H_SERVER, 0);
        return;
    }
    const double tick = floor(env.wall_s * 30) / 30; // half the frames are enough for this
    loud += (sqrtf(clampf(talk.level, 0, 1)) - loud) * .3f;
    if (state != TALK_LISTENING) loud = 0;
    hit(0, 70, SCR_W, 350, H_TALK, 0);
    if (talk.heard[0] || talk.said[0]) { float x = G.cy1; talk_text(); G.cy0 = 0; G.cy1 = x; }
    else if (state == TALK_LISTENING || state == TALK_JOINING) for (int i = 0; i < 11; i++) {
        float wave = fabsf(sinf((float)fmod(tick * 4.3 + i * .9, 6.283185307179586)) * .6f + sinf((float)fmod(tick * 7.1 + i * 1.7, 6.283185307179586)) * .4f);
        float h = 12 + clampf(loud * 1.9f, 0, 1) * (1 - fabsf(i - 5.f) / 8) * (40 + 110 * wave);
        rr(V0 + 4 + i, 184 - 5 + (i - 5) * 24, 190 - h / 2, 10, h, 5, i % 3 == 1 ? RGB(150, 170, 255) : WHITE, state == TALK_LISTENING ? .95f : .35f);
    }
    else if (talk.replay && state != TALK_THINKING) {
        text(V0 + 1, "Hear how you sounded", SCR_W / 2, 142, F24_6, WHITE, 1, 1);
        text(V0 + 2, "This is what your server got.", SCR_W / 2, 178, F21_5, WHITE, .8f, 1);
        if (state != TALK_SPEAKING) pill(V0 + 3, "Play it", 104, 210, 160, 50, false, H_REPLAY, 0);
    }
    else if (state != TALK_THINKING) {
        text(V0 + 1, "Ask me anything", SCR_W / 2, 160, F30_7, WHITE, 1, 1);
        text(V0 + 2, "Tap, then just speak. Or say:", SCR_W / 2, 206, F21_5, WHITE, .8f, 1);
        text(V0 + 3, "Set a 10 minute pasta timer", SCR_W / 2, 234, F21_5, WHITE, .8f, 1);
    }
    if (state == TALK_THINKING) { // above the button, or in the middle
        float y = talk.heard[0] ? 296 : 190;
        for (int i = 0; i < 3; i++) rr(V0 + 16 + i, 184 - 7 + (i - 1) * 28, y - 7, 14, 14, 7, WHITE, .3f + .6f * (.5f + .5f * sinf((float)fmod(tick * 5 - i * .9, 6.283185307179586))));
    }
    static const char *const WORDS[] = { "Tap to ask", "Connecting", "Listening. Tap when you are done.", "Thinking", "Tap to stop" };
    text(V0 + 19, state == TALK_FAILED ? talk.why ? talk.why : "That didn\2t work." : state == TALK_IDLE && talk.said[0] ? "Tap to ask something else" : state == TALK_IDLE && recording() ? "Asking ends your recording" : WORDS[state], SCR_W / 2, 330, F20_6, state == TALK_FAILED ? PEACH : WHITE, .85f, 1);
    if (state == TALK_LISTENING) { float r = 34 + 12 * clampf(loud * 1.9f, 0, 1); rr(V0 + 20, 184 - r, 382 - r, 2 * r, 2 * r, r, RGB(255, 120, 100), .35f); }
    const bool rest = state == TALK_IDLE || state == TALK_FAILED;
    rr(V0 + 21, 150, 348, 68, 68, 34, state == TALK_LISTENING ? RGB(232, 66, 50) : WHITE, rest ? .95f : state == TALK_LISTENING ? 1 : .2f);
    if (rest) image(V0 + 22, IMG_MIC, 184, 382, 1); else rr(V0 + 22, 172, 370, 24, 24, 6, WHITE, 1);
}
/* ---------- timers, stopwatch and alarm ---------- */
#define AMBER RGB(255, 177, 74)
#define CORAL RGB(255, 139, 107)
#define RED RGB(232, 66, 50)
enum { RING_MS = 120000, CHIME_MS = 2400, WHEEL_Y = 180, WHEEL_ROW = 44 };
static const char *const NAMES[] = { "No name", "Tea", "Coffee", "Eggs", "Pasta", "Oven", "Laundry", "Workout", "Focus", "Break", "Nap" }; // to pick from

static int first_done(void) // the one whose alarm is shown, -1 for none
{
    int k = -1;
    for (int i = 0; i < tm.n; i++) if (tm.t[i].state == TIMER_DONE && (k < 0 || tm.t[i].end < tm.t[k].end)) k = i;
    return k;
}
static bool rings(void) { return first_done() >= 0; }
static double timer_left(const ctimer_t *t) { return t->state == TIMER_RUNS ? MAX(0, t->end - st.now) : t->state == TIMER_PAUSED ? t->left : 0; } // in ms
static void timers_view(int v)
{
    if (v == tm.view) return;
    tm.view = v;
    S.view.x = S.view.v = 0; S.view.t = 1; // the new one fades in
}
static void timers_shown(void) { tm.one = MIN(tm.one, MAX(0, tm.n - 1)); timers_view(!tm.n ? TV_SET : tm.n > 1 ? TV_LIST : TV_ONE); S.view.x = 1; S.view.v = 0; }
static void timer_remove(int i)
{
    memmove(&tm.t[i], &tm.t[i + 1], (tm.n - 1 - i) * sizeof tm.t[0]);
    tm.n--;
    if (tm.one > i) tm.one--; else if (tm.one == i || !tm.n) { if (tm.view != TV_SET) timers_view(!tm.n ? TV_SET : tm.n > 1 ? TV_LIST : TV_ONE); tm.one = 0; }
    if (tm.view == TV_LIST && tm.n == 1) timers_view(TV_ONE);
}
static void timer_pause(ctimer_t *t)
{
    if (t->state == TIMER_RUNS) { t->left = timer_left(t); t->state = TIMER_PAUSED; }
    else if (t->state == TIMER_PAUSED) { t->end = st.now + t->left; t->state = TIMER_RUNS; }
}
static bool timer_more(ctimer_t *t, int seconds)
{
    if (t->state == TIMER_DONE) { t->state = TIMER_RUNS; t->end = st.now + seconds * 1000.; t->total = seconds; return true; }
    if (timer_left(t) + seconds * 1000. > 86400e3) return false;
    if (t->state == TIMER_RUNS) t->end += seconds * 1000.; else t->left += seconds * 1000.;
    t->total += seconds;
    return true;
}
static void timer_minute(ctimer_t *t) { timer_more(t, 60); }
static int wheel_value(int i) { const int n = i ? 60 : 24, v = rnd(S.wheel[i].t) % n; return v < 0 ? v + n : v; }
static void wheels_read(void) { for (int i = 0; i < 3; i++) tm.set[i] = wheel_value(i); }
static void wheels_to(int seconds) // the short way round
{
    const int v[3] = { seconds / 3600 % 24, seconds / 60 % 60, seconds % 60 };
    for (int i = 0; i < 3; i++) {
        const int n = i ? 60 : 24;
        int d = v[i] - wheel_value(i);
        if (d > n / 2) d -= n;
        if (d < -n / 2) d += n;
        S.wheel[i].t = rnd(S.wheel[i].t) + d;
    }
    wheels_read();
}
static bool timer_add(int total, const char *name)
{
    if (!total || tm.n == MAX_TIMERS) return false;
    ctimer_t *t = &tm.t[tm.n];
    *t = (ctimer_t){ .state = TIMER_RUNS, .total = total, .end = st.now + total * 1000. };
    snprintf(t->name, NAME, "%s", name);
    tm.one = tm.n++;
    return true;
}
static void timer_start(void)
{
    if (!timer_add(tm.set[0] * 3600 + tm.set[1] * 60 + tm.set[2], tm.name)) return;
    tm.name[0] = 0;
    timers_view(TV_ONE);
}
static bool timers_step(double ms) // true when one has just run out
{
    bool now = false;
    for (int i = 0; i < tm.n; i++) if (tm.t[i].state == TIMER_RUNS && ms >= tm.t[i].end) { tm.t[i].state = TIMER_DONE; now = true; }
    if (now) { tm.rang = tm.chime = ms; tm.hushed = false; tm.shaken = 0; }
    S.alarm.t = rings();
    return now;
}
static void alarm_sound(bool on, double ms)
{
    if (!on || tm.hushed || ms < tm.chime) return;
    tm.strike = 1;
    tm.chime = ms + CHIME_MS;
}
static void alarm_stop(void)
{
    const int i = first_done();
    if (i >= 0) timer_remove(i);
    tm.strike = -1;
    tm.rang = st.now; tm.chime = st.now + 400; tm.hushed = false; tm.shaken = 0; // if another one ran out too, it is next
}
static bool alarm_shaken(float g, float dt) // about a third of a second of real shaking
{
    tm.shaken = g > .8f ? tm.shaken + dt : MAX(0, tm.shaken - dt * .5f);
    if (tm.shaken > .3f) alarm_stop();
    return false;
}
static double watch_ms(double t) { return tm.before + (tm.on ? MAX(0, t - tm.since) : 0); }
static void watch_go(double t)
{
    if (tm.on) tm.before = watch_ms(t);
    tm.since = t;
    tm.on = !tm.on;
}
static void watch_lap(double t) // starts over while it is stopped
{
    if (!tm.on) { tm.before = 0; tm.laps = 0; S.laps.t = 0; S.scroll.t = 0; return; }
    if (tm.laps == MAX_LAPS) return;
    tm.lap[tm.laps++] = watch_ms(t);
    S.laps.t = 1; S.scroll.t = 0;
}

static float digits(int id, const char *s, float x, float y, int fi, uint32_t c, float al, int align) // one picture per character, all digits equally wide. Takes an id for each. Returns the width
{
    int wide = 0;
    float w = 0;
    for (int d = '0'; d <= '9'; d++) wide = MAX(wide, (int)glyph(&font[fi], d)->adv);
    for (const char *p = s; *p; p++) w += (*p >= '0' && *p <= '9' ? wide : (int)glyph(&font[fi], *p)->adv) / 256.f;
    x -= w * align / 2;
    for (const char *p = s; *p; p++) {
        const char one[2] = { *p };
        const float a = (*p >= '0' && *p <= '9' ? wide : (int)glyph(&font[fi], *p)->adv) / 256.f;
        text(id + (int)(p - s), one, x + a / 2, y, fi, c, al, 1);
        x += a;
    }
    return w;
}
static void span(char *s, size_t n, int t) // 1:02:03 or 2:03
{
    if (t >= 3600) snprintf(s, n, "%d:%02d:%02d", t / 3600 % 100, t / 60 % 60, t % 60); else snprintf(s, n, "%d:%02d", t / 60, t % 60);
}
static void span_name(char *s, size_t n, int t) // 1 h 5 min
{
    const int h = t / 3600, m = t / 60 % 60, c = t % 60;
    int k = 0;
    s[0] = 0;
    if (h) k += snprintf(s + k, n - k, "%d h ", h);
    if (m) k += snprintf(s + k, n - k, "%d min ", m);
    if (c) k += snprintf(s + k, n - k, "%d s ", c);
    if (k) s[k - 1] = 0;
}
static int left_seconds(const ctimer_t *t) { return (int)ceil(timer_left(t) / 1000 - .001); }
static float left_part(const ctimer_t *t, float r) // of the ring, in steps of half a pixel so that it is not drawn more often than one can see
{
    const float steps = roundf(PI2 * r * 2);
    return clampf(roundf((float)(timer_left(t) / (t->total * 1000.)) * steps) / steps, 0, 1);
}
/* timers by voice: the assistant's server asks, and gets an answer in words, from which it makes its own */
static void timer_says(char *s, size_t n, const ctimer_t *t)
{
    char all[24], left[24];
    span_name(all, sizeof all, t->total);
    span_name(left, sizeof left, left_seconds(t));
    if (t->name[0]) snprintf(s, n, "%s", t->name); else snprintf(s, n, "%s timer", all);
    const size_t k = strlen(s);
    if (t->state == TIMER_DONE) snprintf(s + k, n - k, ", has run out"); else snprintf(s + k, n - k, ", %s left%s", left, t->state == TIMER_PAUSED ? ", paused" : "");
}
static void timers_say(char *s, size_t n) // adds all of them to a text
{
    for (int i = 0; i < tm.n; i++) {
        char one[64];
        timer_says(one, sizeof one, &tm.t[i]);
        const size_t k = strlen(s);
        snprintf(s + k, n - k, "%s%d: %s.", k ? " " : "", i + 1, one);
    }
    if (!tm.n) { const size_t k = strlen(s); snprintf(s + k, n - k, "%sNo timer is set.", k ? " " : ""); }
}
static bool alike(const char *a, const char *b, bool part) // capitals do not matter. part: b may also be in a, from the start of a word
{
    for (const char *from = a;; a++) {
        if (a > from && a[-1] != ' ' && *a) continue;
        const char *p = a, *q = b;
        while (*q && (*p | (*p >= 'A' && *p <= 'Z' ? 32 : 0)) == (*q | (*q >= 'A' && *q <= 'Z' ? 32 : 0))) p++, q++;
        if (!*q && (part || !*p)) return true;
        if (!part || !*a) return false;
    }
}
static int timer_called(const char *want) // -1: none, -2: it could be several
{
    char name[24], all[24];
    snprintf(name, sizeof name, "%s", want);
    for (size_t k = strlen(name); k > 6 && alike(name + k - 6, " timer", false); k = strlen(name)) name[k - 6] = 0;
    if (!name[0]) return tm.n == 1 ? 0 : tm.n ? -2 : -1;
    if (name[0] >= '1' && name[0] <= '9' && !name[1]) return name[0] - '1' < tm.n ? name[0] - '1' : -1;
    for (int how = 0; how < 3; how++) { // the very name, then one that contains it or, as names are cut off, is contained in it, then how long it was set for
        int k = -1, n = 0;
        for (int i = 0; i < tm.n; i++) {
            const char *s = tm.t[i].name;
            span_name(all, sizeof all, tm.t[i].total);
            if (how == 0 ? alike(s, name, false) : how == 1 ? s[0] && (alike(s, name, true) || alike(name, s, true)) : !s[0] && alike(name, all, true)) k = i, n++;
        }
        if (n) return n > 1 ? -2 : k;
    }
    return -1;
}
void ui_wish(const wish_t *w, char *s, size_t n)
{
    char one[64];
    s[0] = 0;
    if (w->what == WISH_LIST) { timers_say(s, n); return; }
    if (w->what == WISH_START) {
        if (w->seconds < 1 || w->seconds >= 86400) { snprintf(s, n, "Nothing was started: a timer can take 1 second to 23 hours, 59 minutes and 59 seconds."); return; }
        if (!timer_add(w->seconds, w->timer)) { snprintf(s, n, "Nothing was started: there is only room for four timers."); timers_say(s, n); return; }
        timer_says(one, sizeof one, &tm.t[tm.n - 1]);
        snprintf(s, n, "Started: %s.", one);
        const settings_t o = ui_settings();
        if (!o.bell || !o.volume) { const size_t k = strlen(s); snprintf(s + k, n - k, " The device's sound is off, so its alarm will only show on the screen."); }
        return;
    }
    if (!strcmp(w->action, "cancel") && alike(w->timer, "all", false)) {
        const int k = tm.n;
        while (tm.n) timer_remove(tm.n - 1);
        snprintf(s, n, k ? "Cancelled all timers, %d in number." : "No timer is set.", k);
        return;
    }
    const int i = timer_called(w->timer);
    if (i < 0) { snprintf(s, n, !tm.n ? "Nothing was changed." : i == -1 ? "Nothing was changed: no timer is called that." : "Nothing was changed: it is not clear which one is meant."); timers_say(s, n); return; }
    ctimer_t *t = &tm.t[i];
    const char *done = "Now";
    if (!strcmp(w->action, "cancel")) { timer_says(one, sizeof one, t); timer_remove(i); snprintf(s, n, "Cancelled: %s.", one); return; }
    if (!strcmp(w->action, "add")) { if (!w->seconds) done = "Nothing was added, because no time was given"; else if (!timer_more(t, w->seconds)) done = "Nothing was added, because a timer can take at most a day"; }
    else if (!strcmp(w->action, "pause") || !strcmp(w->action, "resume")) {
        const int want = w->action[0] == 'p' ? TIMER_PAUSED : TIMER_RUNS;
        if (t->state == TIMER_DONE) done = "Nothing was changed"; else if (t->state == want) done = "It was like that already"; else timer_pause(t);
    } else done = "Nothing was changed: the action has to be pause, resume, cancel or add";
    timer_says(one, sizeof one, t);
    snprintf(s, n, "%s: %s.", done, one);
}
static void button(int id, const char *s, float x, float w, int look, int kind, int i) // look: 0 quiet, 1 strong, 2 not now. Takes two ids
{
    rr(id, x, 352, w, 58, 29, look == 1 ? st.app == 5 && !rings() ? CORAL : AMBER : WHITE, look == 1 ? .95f : look ? .07f : .16f);
    text(id + 1, s, x + w / 2, 381, F23_6, look == 1 ? INK : WHITE, look == 2 ? .4f : 1, 1);
    if (look != 2) hit(x - 4, 344, w + 8, 72, kind, i);
}
static void sign_pause(int id, float x, float y, float s, bool paused, uint32_t c) // two bars, or a word is too long. Takes six ids
{
    if (!paused) { rr(id, x - s * .7f, y - s, s * .5f, s * 2, s * .2f, c, 1); rr(id + 1, x + s * .2f, y - s, s * .5f, s * 2, s * .2f, c, 1); return; }
    for (int i = 0; i < 6; i++) rr(id + i, x - s * .6f + i * s * .25f, y - s + i * s * .165f, s * .3f, s * 2 - i * s * .33f, 1, c, 1); // a triangle to start it
}
static void timer_set(int v)
{
    char s[24];
    static const float X[3] = { 70, 184, 298 };
    static const char *const UNIT[3] = { "h", "min", "s" };
    rr(v, 16, WHEEL_Y - 24, 336, 48, 22, WHITE, .13f);
    for (int i = 0; i < 3; i++) {
        const int n = i ? 60 : 24, at = rnd(S.wheel[i].x);
        for (int k = -2; k <= 2; k++) {
            const float turn = (at + k - S.wheel[i].x) * .62f, near = cosf(turn); // the numbers sit on a drum
            if (fabsf(turn) > 1.35f) continue;
            const int d = ((at + k) % n + n) % n, id = v + 1 + i * 10 + (k + 2) * 2;
            const float size = 44 * mix(.55f, 1, near), y = WHEEL_Y + sinf(turn) * 72, al = near * near * near, w = size * .3f;
            const uint32_t c = fabsf(turn) < .3f ? WHITE : RGB(255, 222, 184);
            if (i || d > 9) key_picture(id, '0' + d / 10 - 33, X[i] - 18 - w, y, size, c, al);
            key_picture(id + 1, '0' + d % 10 - 33, X[i] - 18 + w, y, size, c, al);
        }
        text(v + 31 + i, UNIT[i], X[i] + 13, WHEEL_Y + 6, F20_6, WHITE, .7f, 0);
        hit(X[i] - 57, 112, 114, 136, H_WHEEL, i);
    }
    static const uint8_t P[4] = { 1, 5, 10, 25 };
    const int total = tm.set[0] * 3600 + tm.set[1] * 60 + tm.set[2];
    for (int i = 0; i < 4; i++) {
        snprintf(s, sizeof s, "%d min", P[i]);
        const float x = 16 + i * 86;
        const bool this = total == P[i] * 60;
        rr(v + 34 + i * 2, x, 252, 78, 40, 20, WHITE, this ? .9f : .14f);
        text(v + 35 + i * 2, s, x + 39, 272, F20_6, this ? INK : WHITE, 1, 1);
        hit(x - 4, 248, 86, 48, H_PRESET, P[i]);
    }
    rr(v + 42, 16, 300, 336, 42, 20, WHITE, .1f);
    text(v + 43, "Name", 34, 321, F21_6, WHITE, .7f, 0);
    text(v + 44, tm.name[0] ? tm.name : "None", 314, 321, F21_6, WHITE, tm.name[0] ? 1 : .6f, 2);
    text(v + 45, ">", 334, 320, F21_6, WHITE, .45f, 2);
    hit(16, 297, 336, 47, H_NAME, 0);
    if (tm.n) { button(v + 46, "Back", 16, 124, 0, H_LIST, 0); button(v + 48, "Start", 150, 202, total ? 1 : 2, H_START, 0); }
    else button(v + 48, "Start", 16, 336, total ? 1 : 2, H_START, 0);
}
static void timer_one(int v)
{
    const ctimer_t *t = &tm.t[tm.one];
    const int l = left_seconds(t);
    const bool paused = t->state == TIMER_PAUSED;
    const uint32_t c = l <= 10 && !paused ? RGB(255, 112, 84) : AMBER;
    char s[24], at[12];
    arc(v, SCR_W / 2, 230, 108, 6, 1, WHITE, .14f);
    arc(v + 1, SCR_W / 2, 230, 108, 6, left_part(t, 108), c, paused ? .5f : 1);
    if (t->name[0]) snprintf(s, sizeof s, "%s", t->name); else span_name(s, sizeof s, t->total);
    text(v + 2, s, SCR_W / 2, 174, F21_6, WHITE, .85f, 1);
    span(s, sizeof s, l);
    digits(v + 3, s, SCR_W / 2, 228, l < 3600 ? F68_6 : F50_6, WHITE, paused ? .6f : 1, 1);
    if (paused) snprintf(s, sizeof s, "Paused");
    else { const int m = (int)((env.hour * 3600 + env.min * 60 + env.sec + timer_left(t) / 1000) / 60) % 1440; clock_text(at, sizeof at, m / 60, m % 60); snprintf(s, sizeof s, "Until %s", at); }
    text(v + 11, s, SCR_W / 2, 284, F21_5, WHITE, .75f, 1);
    if (tm.n < MAX_TIMERS) {
        rr(v + 12, 306, 120, 46, 46, 23, WHITE, .16f);
        rr(v + 13, 320, 141.5f, 18, 3, 1.5f, WHITE, 1); rr(v + 14, 327.5f, 134, 3, 18, 1.5f, WHITE, 1);
        hit(292, 112, 76, 66, H_NEW, 0);
    }
    if (tm.n > 1) {
        rr(v + 15, 16, 120, 46, 46, 23, WHITE, .16f);
        for (int i = 0; i < 3; i++) rr(v + 16 + i, 30, 135 + i * 7, 18, 3, 1.5f, WHITE, 1);
        hit(0, 112, 76, 66, H_LIST, 0);
    }
    button(v + 20, "Cancel", 16, 108, 0, H_CANCEL, tm.one);
    button(v + 22, "+1 min", 130, 108, 0, H_MINUTE, tm.one);
    button(v + 24, paused ? "Resume" : "Pause", 244, 108, 1, H_PAUSE, tm.one);
}
static void timer_list(int v)
{
    char s[24];
    for (int i = 0; i < tm.n; i++, v += 17) {
        const ctimer_t *t = &tm.t[i];
        const float y = 116 + i * 58;
        const bool paused = t->state == TIMER_PAUSED;
        rr(v, 16, y, 336, 52, 20, WHITE, .14f);
        arc(v + 1, 44, y + 26, 15, 2.5f, 1, WHITE, .18f);
        arc(v + 2, 44, y + 26, 15, 2.5f, left_part(t, 15), AMBER, paused ? .5f : 1);
        if (t->name[0]) snprintf(s, sizeof s, "%s", t->name); else span_name(s, sizeof s, t->total);
        text(v + 3, s, 70, y + 26, F21_6, WHITE, 1, 0);
        hit(10, y - 3, 278, 58, H_ONE, i);
        span(s, sizeof s, left_seconds(t));
        digits(v + 4, s, 292, y + 26, F24_6, WHITE, paused ? .55f : 1, 2);
        sign_pause(v + 11, 324, y + 26, 10, paused, WHITE);
        hit(296, y - 3, 72, 58, H_PAUSE, i);
    }
    button(V0 + 5, tm.n < MAX_TIMERS ? "New timer" : "No room for more", 16, 336, tm.n < MAX_TIMERS ? 1 : 2, H_NEW, 0);
}
static void lap_row(int id, float y, int k, double ms, double all, uint32_t c, bool runs) // takes 3 ids, or 9 while it runs
{
    char s[20];
    if (!seen(y, 36)) return;
    snprintf(s, sizeof s, "Lap %d", k + 1);
    text(id, s, 28, y + 18, F21_6, WHITE, .7f, 0);
    long long h = (long long)(ms / 10);
    if (h < 360000) snprintf(s, sizeof s, "%d:%02d.%02d", (int)(h / 6000), (int)(h / 100 % 60), (int)(h % 100)); else span(s, sizeof s, (int)(h / 100));
    if (runs) digits(id + 1, s, 226, y + 18, F22_6, c, 1, 2); else text(id + 1, s, 228, y + 18, F22_6, c, 1, 2);
    if (runs) return;
    span(s, sizeof s, (int)(all / 1000));
    text(id + 2, s, 338, y + 18, F21_5, WHITE, .7f, 2);
}
static void view_watch(int v)
{
    const double t = watch_ms(st.now);
    const long long h = (long long)(t / 10);
    const float q = clampf(S.laps.x, 0, 1), cx = SCR_W / 2, cy = 230;
    char s[20], c[4];
    if (q < 1) { // a dot goes round once a minute
        const float al = 1 - ramp(q, 0, .5f);
        arc(v, cx, cy, 108, 6, 1, WHITE, .14f * al);
        for (int i = 5; i >= 0; i--) {
            const float a = (float)fmod(t / 60000, 1) * PI2 - i * .075f, r = 7 - i * .8f;
            if (t > 0) rr(v + 1 + i, cx + sinf(a) * 108 - r, cy - cosf(a) * 108 - r, r * 2, r * 2, r, AMBER, al * (i ? .5f - i * .08f : 1));
        }
    }
    const int sec = (int)(h / 100), big = sec < 3600 ? F68_6 : F50_6;
    span(s, sizeof s, sec);
    snprintf(c, sizeof c, "%02d", (int)(h % 100));
    const float y = mix(222, 150, q), w = digits(v + 7, s, cx - 24 * q, y, big, WHITE, 1, 1);
    digits(v + 15, c, mix(cx - 18, cx - 24 + w / 2 + 10, q), y + mix(54, 9, q), F30_7, AMBER, 1, 0);
    if (q > 0) {
        const float a = G.a, X = G.x, Y = G.y, y0 = G.cy0, y1 = G.cy1;
        int best = 0, worst = 0;
        G.a *= ramp(q, .4f, 1);
        G.cy1 = MIN(G.cy1, 344 + Y);
        scroll_from(194);
        for (int i = 1; i < tm.laps; i++) {
            #define LAP(i) (tm.lap[i] - ((i) ? tm.lap[(i) - 1] : 0))
            if (LAP(i) < LAP(best)) best = i;
            if (LAP(i) > LAP(worst)) worst = i;
        }
        const double last = tm.laps ? tm.lap[tm.laps - 1] : 0;
        if (tm.laps) lap_row(v + 18, 196, tm.laps, t - last, t, WHITE, true);
        for (int i = tm.laps - 1, row = 1; i >= 0; i--, row++) lap_row(v + 30 + row % 6 * 3, 196 + row * 36, i, LAP(i), tm.lap[i], tm.laps > 1 && i == best ? MINT : tm.laps > 1 && i == worst ? PEACH : WHITE, false);
        scroll_end_at(196 + (tm.laps + 1) * 36, 344);
        G.a = a; G.x = X; G.y = Y; G.cy0 = y0; G.cy1 = y1;
    } else sc.most = 0;
    button(v + 55, tm.on || !t ? "Lap" : "Reset", 16, 124, tm.on ? tm.laps < MAX_LAPS ? 0 : 2 : t > 0 ? 0 : 2, H_LAP, 0);
    button(v + 57, tm.on ? "Stop" : t > 0 ? "Resume" : "Start", 150, 202, 1, H_GO, 0);
}
static void view_timer(void)
{
    static const char *const N[2] = { "Timer", "Stopwatch" };
    const float k = clampf(S.tab.x, 0, 1), X = G.x, a = G.a, Y = G.y;
    rr(V0, 16, 72, 336, 36, 18, WHITE, .12f);
    rr(V0 + 1, 18 + 168 * k, 74, 164, 32, 16, WHITE, .9f);
    for (int i = 0; i < 2; i++) { text(V0 + 2 + i, N[i], 100 + i * 168, 90, F21_6, (k > .5f) == i ? INK : WHITE, 1, 1); hit(10 + i * 174, 64, 174, 48, H_TAB, i); }
    if (k < 1) {
        const float e = clampf(S.view.x, 0, 1);
        G.x = X - rnd(k * SCR_W); G.a = a * e; G.y = Y + rnd((1 - e) * 14);
        const int v = V0 + 10;
        if (tm.view == TV_SET || !tm.n) timer_set(v); else if (tm.view == TV_LIST) timer_list(v); else timer_one(v);
        G.a = a; G.y = Y;
    }
    if (k > 0) { G.x = X + rnd((1 - k) * SCR_W); view_watch(V0 + 79); }
    G.x = X;
}
static void view_name(void) // what the next timer is for
{
    scroll_begin();
    const int n = LEN(NAMES) + 1;
    for (int i = 0; i < n; i++) {
        const float x = 16 + i % 2 * 172, y = 78 + i / 2 * 58;
        if (!seen(y, 52)) continue;
        const bool last = i == n - 1, this = !last && !strcmp(i ? NAMES[i] : "", tm.name);
        rr(V0 + i * 2, x, y, 164, 52, 20, WHITE, this ? .92f : .15f);
        text(V0 + i * 2 + 1, last ? "Type it" : NAMES[i], x + 82, y + 26, F22_6, this ? INK : last ? AMBER : WHITE, 1, 1);
        hit(x - 4, y - 3, 172, 58, last ? H_SPELL : H_NAMED, i);
    }
    scroll_end(78 + (n + 1) / 2 * 58);
}
static void view_soon(void) // on the home screen, beside the date
{
    char s[20];
    int k = -1;
    if (recording()) { // comes first, as nobody should forget that it listens
        span(s, sizeof s, rec.ms / 1000);
        rr(SOON, 194, 165, 142, 34, 17, 0, .4f);
        rr(SOON + 1, 207, 175, 14, 14, 7, RED, 1);
        digits(SOON_T, s, 278, 182, F24_6, WHITE, 1, 1);
        hit(184, 156, 162, 48, H_SOON, 1);
        return;
    }
    for (int i = 0; i < tm.n; i++) if (tm.t[i].state != TIMER_DONE && (k < 0 || (tm.t[i].state == TIMER_PAUSED) < (tm.t[k].state == TIMER_PAUSED)
        || (tm.t[i].state == tm.t[k].state && timer_left(&tm.t[i]) < timer_left(&tm.t[k])))) k = i; // the next one to run out
    if (k < 0 && !tm.on) return;
    const bool still = k >= 0 && tm.t[k].state == TIMER_PAUSED;
    span(s, sizeof s, k >= 0 ? left_seconds(&tm.t[k]) : (int)(watch_ms(st.now) / 1000));
    rr(SOON, 194, 165, 142, 34, 17, 0, .4f);
    arc(SOON + 1, 214, 182, 8, 2, k >= 0 ? left_part(&tm.t[k], 8) : 1, AMBER, still ? .5f : 1);
    digits(SOON_T, s, 278, 182, F24_6, AMBER, still ? .55f : 1, 1);
    hit(184, 156, 162, 48, H_SOON, 0);
}
static void view_alarm(void) // over everything else
{
    static ctimer_t t; // stays while it fades out
    char s[40];
    const int k = first_done();
    const float e = clampf(S.alarm.x, 0, 1);
    if (k >= 0) t = tm.t[k];
    if (e <= .01f) return;
    int more = -1;
    for (int i = 0; i < tm.n; i++) more += tm.t[i].state == TIMER_DONE;
    const bool loud = k >= 0 && !tm.hushed && st.now - tm.rang < RING_MS;
    if (k >= 0) { nhits = 0; hit(0, 0, SCR_W, SCR_H, H_SILENT, 0); }
    G.a = e;
    rr(ALARM, 0, 0, SCR_W, SCR_H, 0, RGB(20, 9, 2), 1);
    const double tick = floor(st.now / 1000 * 30) / 30;
    for (int i = 0; i < 2 && loud; i++) { // rings spread from the clock
        const float p = (float)fmod((tick - floor(tm.rang / 1000)) / 2.4 + i * .5, 1);
        arc(ALARM + 1 + i, SCR_W / 2, 124, 46 + p * 62, 2.5f, 1, AMBER, .7f * (1 - p) * ramp(p, 0, .15f));
    }
    app_icon(ALARM + 3, 2, SCR_W / 2 + (loud ? 4 * sinf((float)fmod(tick * 38, PI2)) * (fmod(tick, 1.2) < .6) : 0), 124, 78, 1);
    if (t.name[0]) snprintf(s, sizeof s, "%s", t.name); else snprintf(s, sizeof s, "Time\2s up");
    text(ALARM + 4, s, SCR_W / 2, 256, F30_7, WHITE, 1, 1);
    const int ago = (int)((st.now - t.end) / 60000);
    span_name(s, sizeof s, t.total);
    if (more > 0) snprintf(s + strlen(s), sizeof s - strlen(s), ", and %d more", more);
    else if (ago > 0) snprintf(s + strlen(s), sizeof s - strlen(s), ", %d min ago", ago);
    else snprintf(s + strlen(s), sizeof s - strlen(s), " timer");
    text(ALARM + 5, s, SCR_W / 2, 296, F22_5, WHITE, .75f, 1);
    if (k >= 0) { button(ALARM + 6, "+1 min", 16, 124, 0, H_AGAIN, 0); button(ALARM + 8, "Stop", 150, 202, 1, H_CANCEL, k); }
    G.a = 1;
}
/* ---------- the recorder ---------- */
static bool audible(void) { return (st.on >> 2 & 1) && rnd(st.vol * 100) > 0; }
static void tape_to(int what, const char *file, int ms) // recorder.c follows in a moment
{
    tape_order_t o = { .what = what, .turn = what == TAPE_PLAY ? ++vr.turn : 0, .ms = ms };
    snprintf(o.file, TAPE_NAME, "%s", file);
    if (what == TAPE_RECORD) { rec.state = TAPE_STARTS; rec.ms = 0; memset(vr.wave, 0, sizeof vr.wave); }
    if (what == TAPE_RECORD || what == TAPE_PLAY) rec.why = vr.old = 0;
    if (ui_tape) ui_tape(&o);
}
static int tape_ms(void) // the length of the one whose page is open, or why it has none
{
    for (int i = 0; i < tapes.n; i++) if (!strcmp(tapes.t[i].file, vr.file)) return tapes.t[i].ms;
    return -9;
}
static void tape_play(void)
{
    if (vr.spot >= tape_ms() - 100) vr.spot = 0;
    vr.plays = true;
    tape_to(TAPE_PLAY, vr.file, vr.spot);
}
static void tape_pause(void)
{
    if (vr.plays) tape_to(TAPE_HUSH, "", 0);
    vr.plays = false;
}
static bool tape_sure(void) { return vr.asked > 0 && st.now - vr.asked < 4000; }
static void tape_step(void)
{
    static double looked = -1e9;
    const bool here = st.app == 5 && S.app.t == 1;
    if (vr.plays && !(here && st.page == P_TAPE)) tape_pause(); // closing the page ends it
    if (vr.plays && rec.turn == vr.turn && !vr.held) {
        if (rec.state == TAPE_PLAYS) vr.spot = rec.ms; else { vr.plays = false; vr.spot = 0; } // it is over
    }
    if (st.app == 5 && st.page == P_TAPE && tape_ms() == -9) { st.page = P_MAIN; sc.back = true; } // it is no longer there
    if (here && rec.card && !rec.known && !recording() && st.now - looked > 1000) { looked = st.now; tape_to(TAPE_LOOK, "", 0); }
    if (rec.beat != vr.beat) {
        memmove(vr.wave, vr.wave + 1, sizeof vr.wave - sizeof *vr.wave);
        vr.wave[WAVE - 1] = clampf(sqrtf(rec.level) * 1.9f, 0, 1);
        vr.beat = rec.beat;
    }
    if (rec.why == vr.old) rec.why = 0;
    if (rec.why != vr.why) { vr.why = rec.why; vr.said = st.now; }
    if (rec.why && st.app == 5 && S.app.x > .9f && st.now - vr.said > 10000) { vr.old = rec.why; rec.why = vr.why = 0; }
    if (rec.why && !(st.app == 5 && S.app.x > .9f)) vr.said = st.now; // waits until somebody can read it
}
static int day_count(int y, int m, int d) { m = (m + 9) % 12; y -= m / 10; return 365 * y + y / 4 - y / 100 + y / 400 + (m * 306 + 5) / 10 + d - 1; }
static bool tape_day(char *s, size_t n, const char *file, char *at, size_t nat, bool whole) // the day, and the time in at. False: it has a name instead
{
    int w[6];
    if (!tape_when(file, w)) return false;
    const int ago = day_count(env.year, env.month, env.day) - day_count(w[0], w[1], w[2]);
    const char *day = DAY[weekday(w[0], w[1], w[2])], *month = MON[w[1] - 1];
    if (ago == 0 || ago == 1) snprintf(s, n, "%s", ago ? "Yesterday" : "Today");
    else if (w[0] != env.year && (ago < 0 || ago > 180)) snprintf(s, n, "%d %.3s %d", w[2], month, w[0]);
    else if (whole) snprintf(s, n, "%s, %d %s", day, w[2], month);
    else snprintf(s, n, "%.3s, %d %.3s", day, w[2], month);
    clock_text(at, nat, w[3], w[4]);
    if (st.twelve) snprintf(at + strlen(at), nat - strlen(at), w[3] < 12 ? " am" : " pm");
    return true;
}
static void tape_title(char s[44], const char *file) // for a name that somebody gave it
{
    char name[TAPE_NAME];
    snprintf(name, sizeof name, "%s", file);
    char *dot = strrchr(name, '.');
    if (dot) *dot = 0;
    plain_text(s, name, 22);
}
static void tape_list(void)
{
    char s[44], day[24], at[12], len[16];
    const float end = 312, y1 = G.cy1, y0 = G.cy0, Y = G.y;
    G.cy1 = MIN(G.cy1, end + G.y);
    scroll_begin();
    float y = 76;
    for (int i = 0; i < tapes.n; i++, y += 58) {
        const tape_t *t = &tapes.t[i];
        if (!seen(y, 52)) continue;
        if (tape_day(day, sizeof day, t->file, at, sizeof at, false)) snprintf(s, sizeof s, "%s, %s", day, at); else tape_title(s, t->file);
        if (t->ms >= 0) span(len, sizeof len, (t->ms + 500) / 1000); else snprintf(len, sizeof len, "%s", t->ms == TAPE_FOREIGN ? "?" : "");
        row(V0 + 30 + i % 7 * 4, y, s, len, H_TAPE, i);
    }
    if (tapes.more) { snprintf(s, sizeof s, "%d older ones are on the card", tapes.more); if (seen(y, 30)) text(V0 + 60, s, SCR_W / 2, y + 14, F20_5, WHITE, .75f, 1); y += 34; }
    scroll_end_at(y - 6, end);
    G.cy0 = y0; G.cy1 = y1; G.y = Y;
}
static void view_recorder(void)
{
    const bool on = recording();
    if (!on && !rec.card) { no_card(); text(V0 + 2, "Recordings are saved on it.", SCR_W / 2, 224, F21_5, WHITE, .8f, 1); return; }
    if (on) {
        char s[16];
        sc.most = 0;
        span(s, sizeof s, rec.ms / 1000);
        digits(V0, s, SCR_W / 2, 122, rec.ms < 3600000 ? F68_6 : F50_6, WHITE, rec.state == TAPE_STARTS ? .5f : 1, 1);
        for (int i = 0; i < WAVE; i++) {
            const float h = 6 + vr.wave[i] * 96;
            rr(V0 + 8 + i, 18 + i * 12, 212 - h / 2, 6, h, 3, i == WAVE - 1 ? CORAL : WHITE, .35f + .6f * i / (WAVE - 1));
        }
        text(V0 + 36, "It goes on in other apps and", SCR_W / 2, 270, F20_5, WHITE, .65f, 1);
        text(V0 + 37, "with the screen off.", SCR_W / 2, 293, F20_5, WHITE, .65f, 1);
    } else if (tapes.n) tape_list();
    else {
        sc.most = 0;
        if (rec.known) {
            app_icon(V0, 5, SCR_W / 2, 136, 74, 1);
            text(V0 + 1, "No recordings yet", SCR_W / 2, 206, F24_6, WHITE, 1, 1);
            text(V0 + 2, "They are saved on the memory card.", SCR_W / 2, 240, F21_5, WHITE, .8f, 1);
        }
    }
    text(V0 + 70, on ? rec.state == TAPE_STARTS ? "Starting" : "Tap to stop" : rec.why ? rec.why : "Tap to record", SCR_W / 2, 330, F20_6, !on && rec.why ? PEACH : WHITE, .85f, 1);
    if (rec.state == TAPE_RECORDS) { const float r = 34 + 12 * vr.wave[WAVE - 1]; rr(V0 + 71, 184 - r, 382 - r, 2 * r, 2 * r, r, RED, .35f); }
    rr(V0 + 72, 150, 348, 68, 68, 34, on ? WHITE : RED, on ? .95f : 1);
    if (on) rr(V0 + 73, 172, 370, 24, 24, 6, RED, 1); else rr(V0 + 73, 169, 367, 30, 30, 15, WHITE, 1);
    hit(118, 338, 132, 86, H_REC, 0);
}
static void view_tape(void) // one recording
{
    char s[44], at[12] = "", len[16];
    const int all = tape_ms();
    const bool fine = all > 0, sure = tape_sure();
    if (tape_day(s, sizeof s, vr.file, at, sizeof at, true)) text(V0 + 1, at, SCR_W / 2, 122, F21_5, WHITE, .75f, 1); else tape_title(s, vr.file);
    text(V0, s, SCR_W / 2, 94, F24_6, WHITE, 1, 1);
    if (fine) {
        const int spot = MIN(vr.spot, all);
        const float w = 312.f * spot / all;
        span(s, sizeof s, spot / 1000);
        digits(V0 + 2, s, SCR_W / 2, 172, all < 3600000 ? F68_6 : F50_6, WHITE, vr.plays || vr.held ? 1 : .7f, 1);
        rr(V0 + 10, 28, 222, 312, 8, 4, WHITE, .22f);
        rr(V0 + 11, 28, 222, MAX(8, w), 8, 4, CORAL, 1);
        rr(V0 + 12, 28 + w - 11, 215, 22, 22, 11, WHITE, 1);
        span(len, sizeof len, (all + 500) / 1000);
        text(V0 + 13, len, 340, 252, F20_5, WHITE, .75f, 2);
        hit(8, 204, 352, 44, H_SPOT, 0);
    } else text(V0 + 13, all == TAPE_FOREIGN ? "The recorder can\2t play this one." : all ? "" : "It is empty.", SCR_W / 2, 200, F21_5, WHITE, .8f, 1);
    if (fine && !(st.on >> 2 & 1)) pill(V0 + 14, "Turn sounds on", 84, 282, 200, 46, false, H_TOGGLE, 2);
    else if (fine) slider(V0 + 16, IMG_VOL, 272, st.vol, H_VOLUME);
    button(V0 + 20, sure ? "Sure?" : "Delete", 16, 124, 0, H_DELETE, 0);
    button(V0 + 22, vr.plays ? "Pause" : vr.spot > 0 ? "Resume" : "Play", 150, 202, fine && (audible() || vr.plays) ? 1 : 2, H_PLAYS, 0);
}
static void page_view(void)
{
    switch (st.page) {
    case P_CLOCK: view_clock(); break;
    case P_WIFI: view_wifi(); break;
    case P_NETWORK: view_network(); break;
    case P_KEYS: view_keys(); break;
    case P_TOWNS: view_towns(); break;
    case P_CARD: view_card(); break;
    case P_SCREEN: view_screen(); break;
    case P_SOUND: view_sound(); break;
    case P_TIME: view_time(); break;
    case P_ZONE: view_zone(); break;
    case P_APPS: view_apps(); break;
    case P_APP: view_app(); break;
    case P_UPDATE: view_update(); break;
    case P_ABOUT: view_about(); break;
    case P_ERASE: view_erase(); break;
    case P_NAME: view_name(); break;
    case P_TAPE: view_tape(); break;
    }
}
static const char *page_name(void)
{
    static const char *const N[] = { "Screen", "Sound", "Date and time", "Time zone", "Apps", "App", "Updates", "About", "Reset", "Name", "Recording" };
    if (st.page >= P_SCREEN) return N[st.page - P_SCREEN];
    return st.page == P_CLOCK ? "Clock" : st.page == P_CARD ? "Memory card" : st.page == P_WIFI || st.page == P_NETWORK ? "Wi-Fi" : st.page == P_TOWNS || kb.town ? "Town" : kb.naming ? "Name" : kb.server ? "Server" : "Password";
}
static void open_wifi(void)
{
    st.app = 8; st.page = P_WIFI; st.list_from = 0;
    if (net.state != NET_OFF) { net.scanning = true; ask(CMD_SCAN, 0, 0); }
}
static void go_back(void)
{
    switch (st.page) {
    case P_KEYS: st.page = kb.naming ? P_NAME : kb.server ? P_MAIN : kb.town ? st.app == 1 ? P_MAIN : P_NETWORK : P_WIFI; break;
    case P_TOWNS: open_keys(KEYS_TOWN); break;
    case P_NETWORK: open_wifi(); break;
    case P_CLOCK: case P_ZONE: st.page = P_TIME; break;
    case P_APP: st.page = P_APPS; break;
    case P_ERASE: st.page = P_ABOUT; break;
    default: st.page = P_MAIN;
    }
    sc.back = true;
}

enum { M_NONE = 1, M_DRAG, M_HOME, M_BACK, M_CTL, M_SHEET, M_CARD, M_OWN, M_SLIDE, M_SCROLL, M_WHEEL };
static struct { bool down, longp; float x, y, x0, y0, gx, gy, s0, path; double t0; int mode, n, icon; hit_t hot; bool hit; spring_t *s; struct { float x, y; double t; } h[12]; } F;

/* ---------- apps from the memory card ---------- */
void (*ui_load_app)(int i);
void *(*ui_app_alloc)(size_t n);
void (*ui_card_look)(void);
static bool plain(int app) { return app >= APPS && shelf.app[app - APPS].plain; }
static bool own_runs(void) { return st.app >= APPS && st.app == run.app && run.state == RUN_READY; }

static void draw_canvas(const op_t *op, const strip_t *d, rect_t c) // on both cores
{
    const int x = op->p[0], y = op->p[1], R = op->p[4];
    if (R) { // while the app opens: stay inside the panel's round corners
        const rect_t p = run.panel;
        for (int i = c.y0, j; i < c.y1; i = j) {
            float e = MAX(p.y0 + R - i - .5f, i + .5f - p.y1 + R);
            int in = e > 0 ? (int)ceilf(R - sqrtf(MAX(0, R * R - e * e))) + 1 : 0;
            j = i + 1;
            if (e <= 0) j = MAX(j, MIN(c.y1, p.y1 - R));
            op_t o = *op;
            o.p[4] = 0;
            rect_t row = { MAX(c.x0, p.x0 + in), i, MIN(c.x1, p.x1 - in), j };
            if (row.x0 < row.x1) draw_canvas(&o, d, row);
        }
        return;
    }
    const rect_t q = { MAX(c.x0 - x, 0), MAX(c.y0 - y, 0), MIN(c.x1 - x, op->p[2]), MIN(c.y1 - y, op->p[3]) };
    if (q.x0 >= q.x1 || q.y0 >= q.y1) return;
    uint16_t *px = d->px - d->r.x0 + x + (y - d->r.y0) * d->stride;
    run.a->draw(op->serial, px, d->stride, q);
    if (op->alpha < 255) for (int i = q.y0; i < q.y1; i++) { uint16_t *o = px + i * d->stride + q.x0; mix_run(o, o, op->alpha >> 3, 0, 0, 0, q.x1 - q.x0); }
}

/* what an app may call */
static int own_print(char *out, size_t size, const char *format, ...)
{
    va_list v;
    va_start(v, format);
    int n = vsnprintf(out, size, format, v);
    va_end(v);
    return n;
}
static void own_log(const char *s) { printf("%s: %s\n", run.app >= APPS ? app_name(run.app) : "app", s); }
static void own_now(app_time_t *t) { *t = (app_time_t){ env.year, env.month, env.day, env.hour, env.min }; }
static void own_tilt(float *right, float *down) { *right = env.tilt[0]; *down = env.tilt[1]; }
static void *own_alloc(size_t n) { return ui_app_alloc ? ui_app_alloc(n) : 0; }
static void own_save(const void *data, size_t n)
{
    if (run.app < APPS || n > sizeof keep.data) return;
    strcpy(keep.id, shelf.app[run.app - APPS].id);
    memcpy(keep.data, data, n);
    keep.n = n; keep.dirty = true; keep.since = st.now;
}
bool ui_app_saved(char id[16], void *data, size_t *n)
{
    if (!keep.dirty || st.now - keep.since < 2000) return false;
    keep.dirty = false;
    memcpy(id, keep.id, 16); memcpy(data, keep.data, keep.n);
    *n = keep.n;
    return true;
}
static void own_knock(const knock_t *k) { if (k->pitch > 0 && run.nknocks < LEN(run.knock)) run.knock[run.nknocks++] = *k; }
static void own_sound_soon(void) { run.wake = true; }
int ui_knocks(knock_t *o, int most) { int n = MIN(run.nknocks, most); memcpy(o, run.knock, n * sizeof *o); run.nknocks = 0; return n; }
bool ui_sound_soon(void) { bool w = run.wake; run.wake = false; return w; }
static int own_add_font(int h, int n, const glyph_t *g, int nk, const kern_t *k, const uint8_t *from)
{
    if (run.fonts == OWN_FONTS) return -1;
    font[FONTS + run.fonts] = (font_t){ g, k, n, nk, h, from };
    return FONTS + run.fonts++;
}
static int own_add_picture(int w, int h, const uint16_t *rgb, const uint8_t *a)
{
    if (run.pictures == MAX_OWN) return -1;
    A[FIRST_OWN + run.pictures] = (asset_t){ w, h, rgb, a, 0, 0 };
    return FIRST_OWN + run.pictures++;
}
static bool own_id(int id) { return id >= 0 && id < APP_IDS; }
static bool own_font(int f) { return f >= 0 && f < FONTS + run.fonts; }
static bool own_pic(int p) { return p >= FIRST_OWN && p < FIRST_OWN + run.pictures; }
static void own_box(int id, float x, float y, float w, float h, float r, uint32_t c, float al) { if (own_id(id)) rr(V0 + id, x, y, w, h, r, c, al); }
static void own_ring(int id, float x, float y, float r, float half, float part, uint32_t c, float al) { if (own_id(id)) arc(V0 + id, x, y, r, half, part, c, al); }
static void own_text(int id, const char *s, float x, float y, int f, uint32_t c, float al, int align) { if (own_id(id) && own_font(f) && s[0]) text(V0 + id, s, x, y, f, c, al, align); }
static int own_text_width(const char *s, int f)
{
    int w = 0;
    if (!own_font(f)) return 0;
    for (const char *c = s; *c; c++) w += glyph(&font[f], *c)->adv + (c[1] ? kern(&font[f], *c, c[1]) : 0);
    return (w + 255) >> 8;
}
static void own_picture(int id, int p, float x, float y, float al) { if (own_id(id) && own_pic(p) && A[p].rgb) image(V0 + id, p, x, y, al); }
static void own_stencil(int id, int p, float x, float y, uint32_t c, float al) { if (own_id(id) && own_pic(p)) mask(V0 + id, p, x, y, c, al); }
static void own_glass(int id, float x, float y, float w, float h, float r, uint32_t tint) { if (own_id(id) && G.a >= 1) glass(V0 + id, x + G.x, y + G.y, w, h, MIN(r, 56), tint); }
static int own_radius;
static void own_canvas(int id, int tag, float x, float y, int w, int h)
{
    int X = rnd(x + G.x), Y = rnd(y + G.y);
    uint8_t a = opacity(1);
    if (!own_id(id) || !a || run.canvas.shown || !run.a->draw) return;
    op_t *o = push(V0 + id, OP_CANVAS, X, Y, X + w, Y + h);
    if (o->type != OP_CANVAS) return;
    o->alpha = a; o->serial = tag;
    o->p[0] = X; o->p[1] = Y; o->p[2] = w; o->p[3] = h; o->p[4] = own_radius;
    run.canvas.shown = true; run.canvas.tag = tag; run.canvas.x = X; run.canvas.y = Y; run.canvas.w = w; run.canvas.h = h;
}
static void own_touch(float x, float y, float w, float h, int act, int kind) { hit(x, y, w, h, kind == TOUCH_DRAG ? H_OWN_DRAG : H_OWN, act); }
static const os_t OS = {
    .api = APP_API, .alloc = own_alloc, .print = own_print, .log = own_log, .now = own_now, .tilt = own_tilt, .save = own_save, .knock = own_knock, .sound_soon = own_sound_soon,
    .add_font = own_add_font, .add_picture = own_add_picture, .box = own_box, .ring = own_ring, .text = own_text, .text_width = own_text_width,
    .picture = own_picture, .stencil = own_stencil, .glass = own_glass, .canvas = own_canvas, .touch = own_touch };

/* bringing it in and letting it go */
static void own_drop(void) // forgets everything that lies in the app's memory
{
    if (run.lent) frost_return(&scene);
    double rest = run.rest;
    if (keep.dirty) keep.since = -1e9; // store it at the next chance
    memset(&run, 0, sizeof run);
    run.app = -1; run.rest = rest;
    ntext = text_used = 0; text_serial++; // pictures of texts go by the number of the font
}
static void own_open(int app)
{
    if (run.app == app && run.state == RUN_READY) { if (run.a->show) run.a->show(); return; }
    if (run.app == app && (run.state == RUN_LOADING || run.state == RUN_PREPARING)) return;
    own_drop();
    run.app = app; run.state = RUN_LOADING; run.since = st.now;
    S.ready.x = S.ready.t = S.ready.v = 0; // fades in when it is ready
    if (ui_load_app) ui_load_app(app - APPS);
}
void ui_app_loaded(int i, app_main_t start, const char *why, const void *saved, size_t n)
{
    if (run.app != APPS + i || run.state != RUN_LOADING) return;
    run.state = RUN_FAILED;
    run.why = why ? why : "It didn\2t start.";
    const app_t *a = start ? start(&OS) : 0;
    if (!a || a->api != APP_API || !a->start || !a->view || !a->start(saved, n)) return;
    run.a = a;
    if (a->show) a->show();
    run.state = RUN_PREPARING;
}
bool ui_card_idle(void) { return st.app < APPS && !F.down; }
void ui_shelf(const shelf_t *s)
{
    own_drop();
    shelf = *s;
    for (int i = 0; i < shelf.n; i++) {
        const uint8_t *p = shelf.app[i].icon;
        for (int k = 0; k < 3; k++) { int w = (int[]){ 78, 74, 64 }[k]; A[FIRST_ICON + i * 3 + k] = (asset_t){ w, w, (const uint16_t *)p, p + w * w * 2, 0, 0 }; p += w * w * 3; }
    }
    place_apps();
    redraw_all = true;
}

static void own_view(float r)
{
    if (run.app != st.app) return;
    own_radius = r;
    if (run.state == RUN_READY) { float a = G.a; G.a *= clampf(S.ready.x, 0, 1); if (G.a > 0) run.a->view(); G.a = a; }
    else if (run.state == RUN_FAILED) {
        char s[44];
        snprintf(s, sizeof s, "%s can\2t open", app_name(run.app));
        text(V0, s, SCR_W / 2, 262, F24_6, WHITE, 1, 1);
        text(V0 + 1, run.why, SCR_W / 2, 298, F21_5, WHITE, .8f, 1);
    } else if (st.now - run.since > 700) text(V0, "Loading", SCR_W / 2, 262, F22_6, WHITE, .8f, 1);
}
static void own_app(float e, float x, float y, float w, float h, float ix, float iy, float z) // on black, without the launcher's glass
{
    float r = run.full ? 0 : 24 + rnd(e * 8) * 4, k = ramp(e, 0, .9f);
    rr(APPV, x, y, w, h, r, 0, 1);
    run.panel = (rect_t){ rnd(x), rnd(y), rnd(x + w), rnd(y + h) };
    nhits = 0;
    hit(0, 0, SCR_W, SCR_H, H_NONE, 0);
    app_icon(APPI, st.app, mix(ix, SCR_W / 2, k), mix(iy, 165, k), mix(z, 78, k), 1 - ramp(e, .3f, .75f) * clampf(S.ready.x, 0, 1));
    G.a = ramp(e, .6f, .96f);
    G.y = (1 - e) * 70;
    if (!run.full) { G.cx0 = x + 3; G.cy0 = y + 3; G.cx1 = x + w - 3; G.cy1 = y + h - 3; }
    if (G.a > 0) own_view(r);
    rr(BAR, 136, 434, 96, 6, 3, WHITE, .5f);
    G.a = 1; G.y = 0; G.cx0 = G.cy0 = 0; G.cx1 = SCR_W; G.cy1 = SCR_H;
}
static bool own_out(void) { return own_runs() && S.app.t == 1 && S.app.x > .9f; }
bool ui_wants_motion(void) { return rings() || (own_out() && run.a->motion && (!run.a->wants_motion || run.a->wants_motion())); }
bool ui_motion(float gx, float gy, float gz, float dt) { if (rings()) return alarm_shaken(hypotf(hypotf(gx, gy), gz), dt); return ui_wants_motion() && !F.down && run.a->motion(gx, gy, gz, dt); }
static bool own_before(float dt, double ms) // memory and movement
{
    const bool here = st.app >= APPS && st.app == run.app, has = run.a && run.a->scratch && plain(run.app);
    if (here && has && !run.lent) { run.lent = true; run.a->scratch(frost_lend(&scene, SMOKE)); }
    if (run.lent && ((st.app >= 0 && !here) || (st.app < 0 && F.down && F.icon >= 0 && F.icon != run.app))) { run.lent = false; run.a->scratch(0); frost_return(&scene); }
    if (run.state == RUN_READY) S.ready.t = 1;
    run.full = here && plain(st.app) && S.app.t == 1 && S.app.x > .998f && !S.app.held;
    run.canvas.shown = false;
    run.moving = here && run.state == RUN_READY && S.app.x > .5f && run.a->step && run.a->step(dt, ms);
    if (st.app >= 0 || F.down) run.rest = ms;
    return run.moving || (here && (run.state == RUN_LOADING || run.state == RUN_PREPARING));
}
static bool own_idle(int app, bool (*more)(void)) // true if the app used the time
{
    if (!run.a) return false;
    if (run.state == RUN_PREPARING) {
        if (S.app.x != S.app.t || S.app.held) return true; // not while it opens
        while (run.a->idle && run.a->idle()) if (!more()) return true;
        run.state = RUN_READY;
        return true;
    }
    const bool home = app < 0 && !F.down && !moving && !spread_.on && st.now - run.rest > 1200; // there is nothing else to do
    if (run.state != RUN_READY || (app != run.app && !home) || !run.a->idle) return false;
    if (!run.lent && run.a->scratch && plain(run.app)) { run.lent = true; run.a->scratch(frost_lend(&scene, SMOKE)); }
    return (app != run.app || !moving) && run.a->idle();
}

static void app_view(void)
{
    static void (*const VIEW[APPS])(void) = { view_music, view_weather, view_timer, view_activity, view_lights, view_recorder, view_calendar, view_level, view_settings, view_talk };
    if (st.app < 0) return;
    float p = S.app.x;
    char s[12];
    if (p <= .004f && S.app.t == 0 && !S.app.held) { st.app = -1; st.page = P_MAIN; return; }
    float e = clampf(p, 0, 1), ix = icon_x(st.app), iy = icon_y(st.app, clampf(S.sheet.x, 0, 1)), z = icon_size(S.sheet.x);
    float x = mix(ix - z / 2, 0, e), y = mix(iy - z / 2, 0, e), w = mix(z, SCR_W, e), h = mix(z, SCR_H, e), k = ramp(e, 0, .9f);
    if (plain(st.app)) { own_app(e, x, y, w, h, ix, iy, z); return; }
    glass(APPV, x, y, w, h, 24 + rnd(e * 8) * 4, app_tint(st.app));
    run.panel = (rect_t){ rnd(x), rnd(y), rnd(x + w), rnd(y + h) };
    nhits = 0;
    hit(0, 0, SCR_W, SCR_H, H_NONE, 0);
    app_icon(APPI, st.app, mix(ix, 52, k), mix(iy, 44, k), mix(z, 40, k), 1);
    G.a = ramp(e, .6f, .96f);
    G.y = (1 - e) * 70;
    G.cx0 = x + 3; G.cy0 = y + 3; G.cx1 = x + w - 3; G.cy1 = y + h - 3;
    text(APPN, st.page ? page_name() : app_name(st.app), 84, 44, F24_6, WHITE, 1, 0);
    clock_text(s, sizeof s, env.hour, env.min);
    if (!st.page && recording() && st.app != 5) rr(APPR, 342, 39, 10, 10, 5, RED, 1);
    if (!st.page) text(APPT, s, 334, 44, F22_6, WHITE, .85f, 2);
    else if (st.page != P_CLOCK) {
        rr(BACK, 256, 24, 92, 40, 20, WHITE, .16f);
        text(BACK + 1, "Back", 302, 44, F21_6, WHITE, 1, 1);
        hit(236, 0, 132, 72, H_BACK, 0);
    }
    if (G.a > 0 && (st.app != 7 || e > .97f)) { if (st.page) page_view(); else if (st.app >= APPS) own_view(24 + rnd(e * 8) * 4); else VIEW[st.app](); }
    rr(BAR, 136, 432, 96, 6, 3, WHITE, .7f);
    G.a = 1; G.y = 0; G.cx0 = G.cy0 = 0; G.cx1 = SCR_W; G.cy1 = SCR_H;
}

/* ---------- gestures ---------- */

static void velocity(float *vx, float *vy)
{
    int a = 0, b = F.n - 1;
    for (int i = 0; i < F.n; i++) if (F.h[b].t - F.h[i].t <= 90) { a = i; break; }
    float dt = MAX(.012f, (float)((F.h[b].t - F.h[a].t) / 1000));
    *vx = (F.h[b].x - F.h[a].x) / dt;
    *vy = (F.h[b].y - F.h[a].y) / dt;
}
static void grab(spring_t *s) { s->held = true; s->v = 0; F.s = s; F.s0 = s->x; }
static bool stop_glide(spring_t *s) // a finger holds what still moves
{
    if (fabsf(s->x - s->t) < .02f) return false;
    s->t = s->x; s->v = 0;
    return true;
}
static void press_none(void) { for (int i = 0; i < MAX_APPS; i++) S.press[i].t = 1; }
static void start_spread(int wall, float x, float y)
{
    if (spread_.on) return;
    spread_.on = true; spread_.wall = st.wall = wall; spread_.x = x; spread_.y = y; spread_.r = 0;
    scene.moving_wall = true;
    glass_wall_changed(&scene, false);
}
static void drag(const hit_t *h, float x)
{
    float v = clampf((x - h->left - 28 - 6 - 31) / 238, 0, 1);
    if (h->kind == H_BRIGHT) st.bri = v;
    if (h->kind == H_VOLUME) st.vol = v;
    if (h->kind == H_SEEK) st.song = clampf((x - 44) / 280, 0, 1) * 212;
    if (h->kind == H_SPOT) { vr.held = true; vr.spot = clampf((x - 28) / 312, 0, 1) * MAX(0, tape_ms() - 200); }
}
static void changed_clock(void)
{
    int n = days_in(env.year, env.month);
    if (env.day > n) env.day = n;
    if (ui_set_clock) ui_set_clock();
}
static void tap(const hit_t *h)
{
    switch (h->kind) {
    case H_APP: if (h->i >= napps()) break; if (h->i >= APPS) own_open(h->i); st.app = h->i; st.page = P_MAIN; S.app.t = 1; S.app.x = MAX(S.app.x, 0); if (h->i == 2) timers_shown(); break;
    case H_TOGGLE: st.on ^= 1 << h->i; S.tog[h->i].t = st.on >> h->i & 1;
        if (h->i) break;
        net.state = !(st.on & 1) ? NET_OFF : net.ssid[0] ? NET_JOINING : NET_IDLE; // net.c follows in a moment
        if (st.on & 1 && (!net.ssid[0] || st.page == P_WIFI)) { S.app.t = 1; open_wifi(); }
        break;
    case H_PLAY: st.play = !st.play; break;
    case H_RESTART: st.song = 0; break;
    case H_TAB: tm.watch = h->i; S.tab.t = h->i; break;
    case H_WHEEL: {
        spring_t *s = &S.wheel[h->i];
        if (fabsf(s->x - s->t) > .3f) s->t = rnd(s->x); // stops it
        else s->t = rnd(s->t) + (F.y0 < WHEEL_Y - WHEEL_ROW / 2 ? -1 : F.y0 > WHEEL_Y + WHEEL_ROW / 2 ? 1 : 0);
        wheels_read();
        break; }
    case H_PRESET: wheels_to(h->i * 60); break;
    case H_START: timer_start(); break;
    case H_NEW: timers_view(TV_SET); break;
    case H_LIST: timers_view(tm.n > 1 ? TV_LIST : TV_ONE); break;
    case H_ONE: if (h->i < tm.n) { tm.one = h->i; timers_view(TV_ONE); } break;
    case H_PAUSE: if (h->i < tm.n) timer_pause(&tm.t[h->i]); break;
    case H_CANCEL: if (rings()) alarm_stop(); else if (h->i < tm.n) timer_remove(h->i); break;
    case H_MINUTE: if (h->i < tm.n) timer_minute(&tm.t[h->i]); break;
    case H_NAME: st.page = P_NAME; break;
    case H_NAMED: snprintf(tm.name, NAME, "%s", h->i ? NAMES[h->i] : ""); st.page = P_MAIN; break;
    case H_SPELL: open_keys(KEYS_NAME); break;
    case H_GO: watch_go(F.t0); break; // from when the finger came down, not when it left
    case H_LAP: watch_lap(F.t0); break;
    case H_SILENT: tm.hushed = true; tm.strike = -1; break;
    case H_AGAIN: { int i = first_done(); if (i >= 0) timer_minute(&tm.t[i]); tm.strike = -1; tm.rang = st.now; tm.chime = st.now + 400; break; }
    case H_SOON: if (h->i) { st.app = 5; st.page = P_MAIN; S.app.t = 1; S.app.x = MAX(S.app.x, 0); break; }
        tm.watch = !tm.n; S.tab.x = S.tab.t = tm.watch; st.app = 2; st.page = P_MAIN; S.app.t = 1; S.app.x = MAX(S.app.x, 0); timers_shown(); break;
    case H_LAMP: st.lamps ^= 1 << h->i; S.lamp[h->i].t = st.lamps >> h->i & 1; break;
    case H_REC:
        if (recording()) { tape_to(TAPE_STOP, "", 0); break; }
        if (net.update.state == UP_LOADING || net.update.state == UP_READY) { rec.why = "Wait until the update is in."; break; } // writing it would leave gaps
        tape_to(TAPE_RECORD, "", 0);
        break;
    case H_TAPE: if (h->i < tapes.n) { snprintf(vr.file, TAPE_NAME, "%s", tapes.t[h->i].file); vr.spot = 0; vr.asked = 0; st.page = P_TAPE; if (audible() && tape_ms() > 0) tape_play(); } break;
    case H_PLAYS: if (vr.plays) tape_pause(); else tape_play(); vr.asked = 0; break;
    case H_DELETE:
        if (!tape_sure()) { vr.asked = st.now; break; }
        tape_pause();
        tape_to(TAPE_DELETE, vr.file, 0);
        go_back();
        break;
    case H_WALL: if (st.wall != h->i) start_spread(h->i, F.x, F.y); break;
    case H_CLOCK: st.page = P_CLOCK; break;
    case H_DONE: go_back(); break;
    case H_BACK: go_back(); break;
    case H_WIFI: open_wifi(); break;
    case H_SCAN: net.scanning = true; st.list_from = 0; ask(CMD_SCAN, 0, 0); break;
    case H_MORE: st.list_from = st.list_from + 5 < net.naps ? st.list_from + 5 : 0; break;
    case H_AP:
        if (h->i >= net.naps) break;
        strcpy(st.joining, net.ap[h->i].ssid);
        if (same_net(st.joining) || (net.ap[h->i].saved && !net.ap[h->i].rssi)) { st.page = P_NETWORK; break; }
        // fall through
    case H_JOIN: {
        bool open = false;
        for (int i = 0; i < net.naps; i++) if (!strcmp(net.ap[i].ssid, st.joining)) { open = net.ap[i].open; break; }
        const bool bad = same_net(st.joining) && net.state == NET_BAD_PASSWORD;
        if (saved_net(st.joining) && !bad) open = false;
        else if (!open && (bad || !same_net(st.joining))) { open_keys(KEYS_PASSWORD); break; }
        net.state = NET_JOINING; strcpy(net.ssid, st.joining); st.page = P_NETWORK;
        ask(CMD_JOIN, st.joining, open ? "" : 0); // 0: the password it already has
        break; }
    case H_FORGET: {
        ap_t *a = saved_net(st.joining);
        if (a) a->saved = false;
        if (same_net(st.joining)) { net.state = NET_IDLE; net.ssid[0] = 0; }
        ask(CMD_FORGET, st.joining, 0); open_wifi();
        break; }
    case H_PLACE: open_keys(KEYS_TOWN); break;
    case H_TOWN:
        if (h->i >= net.ntowns) break;
        if (!place.name[0]) ui_fahrenheit = net.town[h->i].fahrenheit; // later the choice stays as it is
        place = net.town[h->i];
        net.has_weather = net.weather_failed = false;
        st.app = 1; st.page = P_MAIN;
        ask(CMD_WEATHER, 0, 0);
        break;
    case H_CARD: st.page = P_CARD; break;
    case H_PAGE: st.page = h->i; if (h->i == P_UPDATE && net.update.state == UP_NONE && net.state == NET_ON) look_now(); break;
    case H_DIM: st.dim = h->i; break;
    case H_OFF: st.off = h->i; break;
    case H_OFF_USB: st.off_usb = h->i; break;
    case H_RAISE: st.raise = !st.raise; break;
    case H_TWELVE: st.twelve = h->i; break;
    case H_DEGREES: ui_fahrenheit = h->i; break;
    case H_ZONE: st.zone = h->i; go_back(); break;
    case H_TEST: own_knock(&(knock_t){ .speed = 14, .pitch = 1 }); own_knock(&(knock_t){ .speed = 11, .after = .18f, .pitch = 1.3f, .dice = true }); own_knock(&(knock_t){ .speed = 6, .after = .32f, .pitch = 1 }); break;
    case H_ARRANGE: if (h->i < napps()) { st.which = h->i; st.page = P_APP; st.asked = 0; st.cleared = false; } break;
    case H_SHOW: { int k = known(app_id(st.which)); if (st.which < napps() && k >= 0) { order.app[k].hidden = !order.app[k].hidden; place_apps(); } break; }
    case H_SHIFT: if (st.which < napps()) shift_app(st.which, h->i); break;
    case H_CLEAR:
        if (st.which < APPS || st.which >= napps() || st.cleared) break;
        if (!st.asked) { st.asked = st.now; break; }
        if (run.app == st.which) own_drop();
        if (!strcmp(keep.id, app_id(st.which))) keep.dirty = false;
        if (ui_clear) ui_clear(app_id(st.which));
        st.cleared = true;
        break;
    case H_CHECK: look_now(); break;
    case H_UPDATE: if (recording()) tape_to(TAPE_STOP, "", 0);
        net.update.state = UP_LOADING; net.update.percent = 0; ask(CMD_UPDATE, 0, 0); break;
    case H_STOP: ask(CMD_STOP, 0, 0); break;
    case H_DAILY: st.look = !st.look; break;
    case H_SERVER: open_keys(KEYS_SERVER); break;
    case H_TALK: talk_to(talk.state == TALK_LISTENING ? ASK_SEND : ui_talking() ? ASK_STOP : ASK_START); break;
    case H_REPLAY: talk_to(ASK_REPLAY); break;
    case H_SYSTEM: if (ui_system) ui_system(h->i); break;
    case H_LOOK: if (ui_card_look) ui_card_look(); break;
    case H_OWN: case H_OWN_DRAG: if (own_runs() && run.a->tap) run.a->tap(h->i); break;
    case H_UNIT: ui_fahrenheit = !ui_fahrenheit; break;
    case H_UP: case H_DN: {
        int d = h->kind == H_UP ? 1 : -1;
        if (h->i) env.min = (env.min + 60 + d) % 60; else env.hour = (env.hour + 24 + d) % 24;
        changed_clock();
        break; }
    case H_DAY: env.day = env.day % days_in(env.year, env.month) + 1; changed_clock(); break;
    case H_MONTH: env.month = env.month % 12 + 1; changed_clock(); break;
    case H_YEAR: env.year = env.year >= 2035 ? 2026 : env.year + 1; changed_clock(); break;
    }
}
void ui_down(float x, float y, double t)
{
    if (F.down) return;
    memset(&F, 0, sizeof F);
    F.down = true; F.x = F.x0 = x; F.y = F.y0 = y; F.t0 = t; F.n = 1; F.icon = -1;
    F.h[0].x = x; F.h[0].y = y; F.h[0].t = t;
    for (int i = nhits - 1; i >= 0; i--) {
        const hit_t *h = &hits_[i];
        if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) { F.hot = *h; F.hit = true; break; }
    }
    if (st.app >= 0 ? stop_glide(&S.scroll) : S.sheet.t > .5f && stop_glide(&S.slide)) { F.longp = true; F.hit = false; } // and touches nothing
    if (F.hit && F.hot.kind == H_APP) { F.icon = F.hot.i; S.press[F.icon].t = .86f; }
    if (F.hit && F.hot.kind == H_KEY) keys_down(F.hot.i, x, y, t);
    if (!F.hit || !quiet(F.hot.kind)) S.lens.t = 1;
}
static float rub(float v) { return v < 0 ? v * .25f : v > 1 ? 1 + (v - 1) * .25f : v; }
void ui_move(float x, float y, double t)
{
    if (!F.down) return;
    float mx = x - F.x, my = y - F.y;
    F.x = x; F.y = y;
    if (F.n == 12) { memmove(F.h, F.h + 1, sizeof F.h[0] * 11); F.n--; }
    F.h[F.n].x = x; F.h[F.n].y = y; F.h[F.n++].t = t;
    float dx = x - F.x0, dy = y - F.y0;
    if (F.hit && F.hot.kind == H_KEY) { keys_move(F.hot.i, x, y, hypotf(dx, dy)); return; }
    if (F.mode == M_DRAG) { drag(&F.hot, x); return; }
    if (F.hit && F.hot.kind == H_OWN_DRAG && (!F.mode || F.mode == M_OWN) && !(!F.mode && F.x0 < 24 && dx > fabsf(dy))) { // the app gets the movement
        F.path += hypotf(mx, my);
        if (F.path > 14) { F.mode = M_OWN; if (own_runs() && run.a->drag) run.a->drag(F.hot.i, mx, my, false); }
        return;
    }
    if (!F.mode && hypotf(dx, dy) > 10) {
        press_none();
        bool v = fabsf(dy) > fabsf(dx);
        F.mode = M_NONE;
        if (F.hit && is_drag(F.hot.kind) && !v) { F.mode = M_DRAG; drag(&F.hot, x); return; } // sideways moves the slider, up or down still swipes
        if (F.hit && F.hot.kind == H_WHEEL && v) { F.mode = M_WHEEL; grab(&S.wheel[F.hot.i]); }
        else if ((st.app == 8 || (st.app == 9 && !st.page) || (st.app == 5 && !st.page && F.y0 > sc.top) || (st.app == 2 && sc.page >= 0 && F.y0 > sc.top)) && v && sc.most > 0 && F.y0 < sc.low) { F.mode = M_SCROLL; grab(&S.scroll); S.lens.t = 0; }
        else if (st.app >= 0) { if (v ? dy < 0 && F.y0 > 300 : dx > 0 && F.x0 < 56) { F.mode = v ? M_HOME : M_BACK; grab(&S.app); } }
        else if (S.ctl.t > .5f) { if (v && dy < 0) { F.mode = M_CTL; grab(&S.ctl); } }
        else if (S.sheet.t > .5f && v && slide_most() > 0 && (dy < 0 || S.slide.x > .02f)) { F.mode = M_SLIDE; grab(&S.slide); S.lens.t = 0; }
        else if (S.sheet.t > .5f) { if (v && dy > 0) { F.mode = M_SHEET; grab(&S.sheet); } }
        else if (v) { F.mode = dy < 0 ? M_SHEET : M_CTL; grab(dy < 0 ? &S.sheet : &S.ctl); }
        else { F.mode = M_CARD; grab(&S.card); }
        F.gx = x; F.gy = y;
    }
    if (!F.s) return;
    float ex = x - F.gx, ey = y - F.gy, v;
    switch (F.mode) {
    case M_SHEET: F.s->x = rub(F.s0 - ey / 316); break;
    case M_CTL: F.s->x = rub(F.s0 + ey / 320); break;
    case M_CARD: v = F.s0 - ex / 352; F.s->x = v < 0 ? v * .3f : v > 3 ? 3 + (v - 3) * .3f : v; break;
    case M_SLIDE: case M_SCROLL: { float most = F.mode == M_SLIDE ? slide_most() : sc.most; v = F.s0 - ey / 100; F.s->x = v < 0 ? v * .3f : v > most ? most + (v - most) * .3f : v; break; }
    case M_WHEEL: F.s->x = F.s0 - ey / WHEEL_ROW; break;
    case M_HOME: F.s->x = clampf(F.s0 + ey / 380, .12f, 1); break;
    case M_BACK: F.s->x = clampf(F.s0 - ex / 420, .12f, 1); break;
    }
}
void ui_up(void)
{
    if (!F.down) return;
    F.down = false;
    S.lens.t = 0;
    press_none();
    if (F.hit && F.hot.kind == H_KEY) { keys_up(F.hot.i, F.x >= F.hot.x && F.x < F.hot.x + F.hot.w && F.y >= F.hot.y && F.y < F.hot.y + F.hot.h); return; }
    if (F.hit && F.hot.kind == H_SPOT && (F.mode == M_DRAG || (!F.mode && !F.longp))) { drag(&F.hot, F.x); vr.held = false; if (vr.plays) tape_play(); return; }
    float vx, vy;
    velocity(&vx, &vy);
    if (!F.mode) {
        if (F.longp) return;
        if (F.hit && is_drag(F.hot.kind)) drag(&F.hot, F.x); else if (F.hit) tap(&F.hot); else if (S.ctl.t > .5f) S.ctl.t = 0;
        return;
    }
    if (F.mode == M_OWN && own_runs() && run.a->drag) run.a->drag(F.hot.i, 0, 0, true);
    spring_t *s = F.s;
    if (!s) return;
    s->held = false;
    switch (F.mode) {
    case M_SHEET: s->v = -vy / 316; s->t = s->x + s->v * .18f > .5f; break;
    case M_CTL: s->v = vy / 320; s->t = s->x + s->v * .18f > .5f; break;
    case M_CARD: s->v = -vx / 352; { float o = rnd(F.s0); s->t = clampf(rnd(s->x + s->v * .16f), MAX(0, o - 1), MIN(3, o + 1)); } break;
    case M_SLIDE: case M_SCROLL: s->v = -vy / 100; s->t = clampf(s->x + s->v * .28f, 0, F.mode == M_SLIDE ? slide_most() : sc.most); break;
    case M_WHEEL: s->v = clampf(-vy / WHEEL_ROW, -60, 60); s->t = rnd(s->x + s->v * .22f); wheels_read(); break;
    case M_HOME: s->v = vy / 380; s->t = s->x + s->v * .2f < .72f ? 0 : 1; break;
    case M_BACK: s->v = -vx / 420; s->t = s->x + s->v * .2f < .78f ? 0 : 1; break;
    }
}
void ui_home(void)
{
    if (F.down) return;
    if (rings()) { alarm_stop(); return; }
    if (S.app.t > 0 && own_runs() && run.a->back) run.a->back();
    if (S.app.t > 0 && st.page) st.page = P_MAIN;
    if (S.app.t > 0) S.app.t = 0; else S.sheet.t = 0;
    S.ctl.t = 0;
}

static void let_go(void) // the alarm takes the screen away from the finger
{
    vr.held = false;
    if (!F.down) return;
    if (F.s) F.s->held = false;
    if (F.hit && F.hot.kind == H_KEY) kb.key = kb.from = kb.part = -1;
    if (F.mode == M_OWN && own_runs() && run.a->drag) run.a->drag(F.hot.i, 0, 0, true);
    if (F.mode == M_WHEEL) { F.s->t = rnd(F.s->x); wheels_read(); }
    F.down = false;
    S.lens.t = 0;
    press_none();
}
bool ui_ringing(double ms)
{
    if (timers_step(ms)) { let_go(); if (ui_talking()) talk_to(ASK_STOP); tape_pause(); }
    return rings() && ms - tm.rang < RING_MS;
}
int ui_chime(void) { int c = tm.strike; tm.strike = 0; return c; }

/* ---------- dirty areas ---------- */
static rect_t dirty[MAX_ITEMS];
static int nd;
static int area(rect_t r) { return (r.x1 - r.x0) * (r.y1 - r.y0); }
static bool touch(rect_t a, rect_t b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }
static void add(rect_t r) // keeps the list short by joining areas when that costs few extra pixels
{
    r = (rect_t){ MAX(0, r.x0) & ~1, MAX(0, r.y0) & ~1, MIN(SCR_W, (r.x1 + 1) & ~1), MIN(SCR_H, (r.y1 + 1) & ~1) }; // the panel needs even windows
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return;
    for (int i = 0; i < nd; i++) {
        rect_t u = { MIN(r.x0, dirty[i].x0), MIN(r.y0, dirty[i].y0), MAX(r.x1, dirty[i].x1), MAX(r.y1, dirty[i].y1) };
        if (area(u) > area(r) + area(dirty[i]) + 700) continue;
        r = u;
        dirty[i] = dirty[--nd];
        i = -1; // the bigger area may now join others
    }
    if (nd < LEN(dirty)) dirty[nd++] = r;
}
static int band(int r) { int B = MIN(BEZEL, r); return (int)ceilf(MAX(B, r - (r - B) * .7071f)) + 2; }
static void add_rim(const op_t *a, const op_t *b) // the inside of moving glass stays the same, so only its edges count
{
    int ax = a->p[0] / 2, ay = a->p[1] / 2, aX = ax + a->p[2] / 2, aY = ay + a->p[3] / 2, bx = b->p[0] / 2, by = b->p[1] / 2, bX = bx + b->p[2] / 2, bY = by + b->p[3] / 2;
    int k = MAX(band(a->p[4] / 2), band(b->p[4] / 2)), x0 = MIN(ax, bx) - 1, x1 = MAX(aX, bX) + 1, y0 = MIN(ay, by) - 1, y1 = MAX(aY, bY) + 1;
    int l = MAX(ax, bx) + k, r = MIN(aX, bX) - k, t = MAX(ay, by) + k, e = MIN(aY, bY) - k;
    if (l >= r || t >= e) { add((rect_t){ x0, y0, x1, y1 }); return; }
    add((rect_t){ x0, y0, x1, t }); add((rect_t){ x0, e, x1, y1 }); add((rect_t){ x0, t, l, e }); add((rect_t){ r, t, x1, e });
}
static void find_changes(void)
{
    static uint8_t at[MAX_IDS];
    const item_t *old = list[!cur], *now = list[cur];
    memset(at, 0, sizeof at);
    for (int i = 0; i < count[!cur]; i++) at[old[i].id] = i + 1;
    for (int i = 0; i < count[cur]; i++) {
        const op_t *o = &now[i].op, *p = at[now[i].id] ? &old[at[now[i].id] - 1].op : 0;
        at[now[i].id] = 0;
        if (!p) { add(o->b); continue; }
        bool lit = light_x != was_lx || light_y != was_ly;
        if (o->type == OP_GLASS && p->type == OP_GLASS && frost_key(o) == frost_key(p)) { if (memcmp(o->p, p->p, sizeof o->p) || lit) add_rim(p, o); }
        else if (memcmp(o, p, sizeof *o) || (lit && o->type == OP_GLYPH)) { add(p->b); add(o->b); }
    }
    for (int i = 0; i < count[!cur]; i++) if (at[old[i].id]) add(old[i].op.b);
}

/* ---------- a new wallpaper spreads from the finger ---------- */
static void spread_step(float dt)
{
    if (!spread_.on) return;
    const uint16_t *nw = wallpaper(spread_.wall, 0), *nb = wallpaper(spread_.wall, 1);
    float r0 = spread_.r, r1 = spread_.r = r0 + dt * 620;
    uint32_t keys[4];
    int nk = 0;
    for (int i = 0; i < count[cur]; i++) if (list[cur][i].op.type == OP_GLASS) { // glass on screen follows along, the rest is made again later
        uint32_t k = frost_key(&list[cur][i].op);
        bool have = false;
        for (int j = 0; j < nk; j++) have |= keys[j] == k;
        if (!have && nk < 4) keys[nk++] = k;
    }
    bool last = r1 > 580;
    for (int y = 0; y < SCR_H; y++) {
        float dy = y - spread_.y, q = r1 * r1 - dy * dy, q0 = r0 * r0 - dy * dy;
        if (q < 0) continue;
        int half = (int)sqrtf(q), in = q0 > 0 ? (int)sqrtf(q0) - 1 : -1, cx = (int)spread_.x;
        int a = MAX(0, cx - half), b = MIN(SCR_W, cx + half + 1), c = in > 0 ? MAX(a, MIN(b, cx - in)) : b, d = in > 0 ? MIN(b, MAX(a, cx + in)) : b;
        const int span[2][2] = { { a, c }, { d, b } };
        for (int k = 0; k < 2; k++) {
            int n = span[k][1] - span[k][0], at = y * SCR_W + span[k][0];
            if (n <= 0) continue;
            memcpy(wall_px + at, nw + at, n * 2);
            memcpy(blur_px + at, nb + at, n * 2);
        }
    }
    for (int k = 0; k < nk; k++) { // rows of the ring, tinted again
        int y0 = MAX(0, (int)(spread_.y - r1) - 1), y1 = MIN(SCR_H, (int)(spread_.y + r1) + 2);
        frost_copy(&scene, keys[k], y0 * SCR_W, (y1 - y0) * SCR_W);
    }
    for (int ty = 0; ty < SCR_H; ty += 56) for (int tx = 0; tx < SCR_W; tx += 46) {
        float nx = clampf(spread_.x, tx, tx + 46) - spread_.x, ny = clampf(spread_.y, ty, ty + 56) - spread_.y;
        float fx = MAX(spread_.x - tx, tx + 46 - spread_.x), fy = MAX(spread_.y - ty, ty + 56 - spread_.y);
        if (hypotf(nx, ny) > r1 + 2 || hypotf(fx, fy) < r0 - 3) continue;
        add((rect_t){ tx - 32, ty - 32, tx + 46 + 32, ty + 56 + 32 }); // edges bend light by up to 30 px
    }
    if (last) {
        memcpy(wall_px, nw, SCR_W * SCR_H * 2);
        memcpy(blur_px, nb, SCR_W * SCR_H * 2);
        spread_.on = scene.moving_wall = false;
        glass_wall_changed(&scene, true);
        redraw_all = true;
    }
}

/* ---------- one frame ---------- */
static frame_t frame;
static op_t ops[MAX_ITEMS];
static lens_t lens, last_lens;
static bool has_lens, had_lens, moving;
static float lens_x, lens_y;

bool ui_touched(void) { return F.down; }
bool ui_busy(void) { return moving || F.down || spread_.on; }
void ui_redraw(void) { redraw_all = true; }

static void find_lens(void)
{
    float k = clampf(S.lens.x, 0, 1.15f), vx = 0, vy = 0;
    has_lens = false;
    if (k <= .03f) return;
    if (F.down) { lens_x = F.x; lens_y = F.y; if (F.n > 2) velocity(&vx, &vy); }
    float R = 58 * k, rx = R * (1 + clampf(fabsf(vx) / 5000 - fabsf(vy) / 9000, -.12f, .22f)), ry = R * (1 + clampf(fabsf(vy) / 5000 - fabsf(vx) / 9000, -.12f, .22f));
    lens = (lens_t){ { MAX(0, (int)floorf(lens_x - rx - 1)), MAX(0, (int)floorf(lens_y - ry - 1)), MIN(SCR_W, (int)ceilf(lens_x + rx + 1)), MIN(SCR_H, (int)ceilf(lens_y + ry + 1)) },
        rnd(lens_x * 2) * .5f, rnd(lens_y * 2) * .5f, rnd(rx * 2) * .5f, rnd(ry * 2) * .5f, roundf(clampf(k, 0, 1) * 50) / 50 };
    has_lens = lens.b.x1 > lens.b.x0 && lens.b.y1 > lens.b.y0 && lens.rx > 1 && lens.ry > 1;
}

const frame_t *ui_frame(float dt, double ms)
{
    st.now = ms;
    if (dt > .05f) dt = .05f;
    alarm_sound(ui_ringing(ms), ms);
    S.bubx.t = st.app == 7 ? -env.tilt[0] : S.bubx.t;
    S.buby.t = st.app == 7 ? -env.tilt[1] : S.buby.t;
    moving = step(dt);
    moving |= own_before(dt, ms);
    nd = 0;
    spread_step(dt);
    if (F.down && !F.mode && !F.longp && ms - F.t0 > 520 && !F.hit && st.app < 0 && S.ctl.t < .5f && S.sheet.t < .5f) { F.longp = true; start_spread((st.wall + 1) % 3, F.x, F.y); }
    if (F.down && F.hit && F.hot.kind == H_KEY && F.hot.i == KB_DEL && st.page == P_KEYS && ms - kb.since > (kb.repeated ? 90 : 500)) { press_key(K_DEL); kb.repeated = true; kb.since = ms; } // holding Del keeps deleting
    moving |= keys_step(dt);
    float a = -.53f + env.light[0] * 1.1f, b = -.85f + env.light[1] * 1.1f, l = hypotf(a, b);
    if (l < .001f) l = 1;
    light_x = roundf(a / l * 25) / 25; light_y = roundf(b / l * 25) / 25;
    glass_light(&scene, light_x, light_y);
    if (st.play) { st.song_dt += dt; if (st.song_dt >= 1) { st.song = fmodf(st.song + floorf(st.song_dt), 212); st.song_dt = fmodf(st.song_dt, 1); } }

    turn_page();
    talk_step();
    tape_step();
    if (S.sheet.t < .5f) S.slide.t = 0; else if (!S.slide.held) S.slide.t = MIN(S.slide.t, slide_most());

    cur = !cur;
    count[cur] = nhits = 0;
    if (ntext > MAX_TEXT * 3 / 4 || text_used > TEXT_BYTES * 3 / 4) { ntext = text_used = 0; text_serial++; }
    G.a = 1; G.x = G.y = G.cx0 = G.cy0 = 0; G.cx1 = SCR_W; G.cy1 = SCR_H;
    if (S.alarm.x < 1 || S.alarm.t < 1) {
        if (!run.full) home(); // nothing of it shows behind the app
        app_view();
    }
    view_alarm();
    if (env.note[0]) { rr(NOTEB, 74, 4, 220, 28, 14, 0, .75f); text(NOTE, env.note, SCR_W / 2, 18, F20_5, WHITE, 1, 1); }
    find_changes();
    if (run.canvas.shown && run.a->changed) {
        rect_t r[APP_MAX_RECTS];
        int k = run.a->changed(run.canvas.tag, r), X = run.canvas.x, Y = run.canvas.y;
        for (int i = 0; i < k && i < APP_MAX_RECTS; i++) add((rect_t){ MAX(X, (r[i].x0 + X) & ~7), MAX(Y, r[i].y0 + Y), MIN(X + run.canvas.w, (r[i].x1 + X + 7) & ~7), MIN(Y + run.canvas.h, r[i].y1 + Y) }); // apps may draw eight pixels at a time
    }
    find_lens();
    bool same = has_lens && had_lens && !memcmp(&lens, &last_lens, sizeof lens) && light_x == was_lx && light_y == was_ly;
    if (had_lens && !same) add(last_lens.b);
    if (has_lens && !same) add(lens.b);
    if (redraw_all) { nd = 0; add((rect_t){ 0, 0, SCR_W, SCR_H }); redraw_all = false; }
    bool lens_drawn = has_lens && !same;
    if (has_lens && same) for (int i = 0; i < nd; i++) if (touch(dirty[i], lens_box(&lens))) { add(lens.b); lens_drawn = true; break; }
    had_lens = has_lens; last_lens = lens;
    was_lx = light_x; was_ly = light_y;

    int n = 0;
    for (int i = 0; i < count[cur]; i++) ops[n++] = list[cur][i].op;
    if (nd) for (int i = 0; i < n; i++) if (ops[i].type == OP_GLASS) frost_need(&scene, frost_key(&ops[i]));
    frame = (frame_t){ .rects = dirty, .ops = ops, .lens = lens_drawn ? &lens : 0, .nrects = nd, .nops = n, .lx = light_x, .ly = light_y };
    return &frame;
}

// While nothing much is drawn: pictures for what is on screen first, then for what a touch may bring.
void ui_prefetch(bool (*more)(void))
{
    if (bake_some(&scene, &frame, more) || !more()) return;
    int app = st.app >= 0 ? st.app : F.down ? F.icon : -1;
    if (own_idle(app, more)) return;
    if (app >= APPS && plain(app)) app = -1;
    uint32_t key = app < 0 ? SMOKE : app_tint(app);
    static const uint8_t R[3] = { 50, 38, 54 };
    if (app < 0) { for (int i = 0; i < 3 && more(); i++) corner_need(&scene, SMOKE, R[i]); return; }
    if (!spread_.on) frost_need(&scene, key);
    for (int r = 56; r >= 24 && more(); r -= 4) corner_need(&scene, key, r);
}

/* ---------- start and settings ---------- */
static void take_wall(int i)
{
    st.wall = i;
    memcpy(wall_px, wallpaper(i, 0), SCR_W * SCR_H * 2);
    memcpy(blur_px, wallpaper(i, 1), SCR_W * SCR_H * 2);
    glass_wall_changed(&scene, true);
    redraw_all = true;
}
bool ui_init(const void *assets, const void *letters, void *(*alloc)(size_t))
{
    flash = assets;
    if (!keys_init(letters)) return false;
    if (memcmp(flash, "GLA1", 4) || u32(flash + 4) != IMG_COUNT || u32(flash + 8) != DIGITS || u32(flash + 12) != FONTS) return false;
    size_t n = u32(flash + 40); // pictures and digits are drawn often, so they move to faster memory
    uint8_t *ram = alloc(n);
    text_mem = alloc(TEXT_BYTES);
    wall_px = alloc(SCR_W * SCR_H * 2);
    blur_px = alloc(SCR_W * SCR_H * 2);
    if (!ram || !text_mem || !wall_px || !blur_px) return false;
    memcpy(ram, flash, n);
    int most = 0;
    for (int i = 0; i < IMG_COUNT + DIGITS; i++) {
        const uint8_t *h = ram + 64 + i * 12, *p = (u32(h + 8) < n ? ram : flash) + u32(h + 8);
        asset_t *a = &A[i];
        memcpy(&a->w, h, 2);
        memcpy(&a->h, h + 2, 2);
        int px = a->w * a->h;
        if (i < IMG_COUNT) { a->rgb = (const uint16_t *)p; a->a = p + u32(h + 4); continue; }
        digit_oy[i - IMG_COUNT] = u32(h + 4);
        a->a = p; a->nx = (const int8_t *)p + px; a->ny = a->nx + px;
        most = MAX(most, px);
    }
    for (int i = 0; i < FONTS; i++) {
        const uint8_t *h = flash + 64 + (IMG_COUNT + DIGITS) * 12 + i * 20;
        uint16_t height;
        memcpy(&height, h + 2, 2);
        font[i] = (font_t){ (const glyph_t *)(flash + u32(h + 8)), (const kern_t *)(flash + u32(h + 16)), (int)u32(h + 4), (int)u32(h + 12), height, flash };
    }
    scene.canvas = draw_canvas;
    place_apps();
    if (!glass_pools(&scene, most, alloc)) return false;
    scene.wall = wall_px; scene.blur = blur_px; scene.assets = A;
    G.cx1 = SCR_W; G.cy1 = SCR_H;
    glass_init();
    springs_init();
    take_wall(0);
    return true;
}
void ui_load(const settings_t *s)
{
    st.on = s->wifi | s->bt << 1 | s->bell << 2; st.lamps = s->lamps; st.bri = s->brightness / 100.f; st.vol = s->volume / 100.f;
    st.dim = MIN(s->dim, 3); st.off = MIN(s->off, 3); st.off_usb = MIN(s->off_usb, 3); st.raise = s->raise; st.twelve = s->twelve; st.zone = s->zone; st.look = s->look;
    tm.set[0] = s->timer[0] % 24; tm.set[1] = s->timer[1] % 60; tm.set[2] = s->timer[2] % 60;
    springs_init();
    if (s->wall < 3 && s->wall != st.wall) take_wall(s->wall);
}
settings_t ui_settings(void)
{
    return (settings_t){ st.wall, st.on & 1, st.on >> 1 & 1, st.on >> 2 & 1, st.lamps, rnd(st.bri * 100), rnd(st.vol * 100), { 0 }, st.dim, st.off, st.off_usb, st.raise, st.twelve, st.zone, st.look, { tm.set[0], tm.set[1], tm.set[2] } };
}
int ui_dim_after(void) { return DIM[st.dim]; }
int ui_off_after(bool usb) { return usb ? OFF_USB[st.off_usb] : OFF[st.off]; }
void ui_keys(int what) { open_keys(what); } // for the PC test
void ui_open(int app) { if (app >= APPS) own_open(app); st.page = P_MAIN; st.app = app; S.app.t = 1; S.app.x = MAX(S.app.x, 0); } // for tests
void ui_page(int page) { ui_open(8); st.page = page; st.which = 8; } // for tests
void ui_timer(int seconds, const char *name) { tm.set[0] = seconds / 3600; tm.set[1] = seconds / 60 % 60; tm.set[2] = seconds % 60; snprintf(tm.name, NAME, "%s", name); timer_start(); } // for tests
