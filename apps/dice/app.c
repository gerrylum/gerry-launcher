// The dice roller: its screens, to the pixel as in the design. The dice themselves are in dice.c.
#include <string.h>
#include "dice.h"
#include "dice_assets.h"
APP_FILE(dice_bin, "dice.bin");

#define WHITE 0xFFFFFF
#define BUTTON 0x1f1f23
static const os_t *os;
static int font[DICE_FONTS], sign_[DICE_IMGS];
static dice_set_t dice = { 0, 6, 2, 0, 0, 0 };
static enum { ROLL, LOOKS, OWN, COUNT } page;
static int peek;       // the look being shown
static float turn;     // of the die that shows it
static double now_ms;
static bool rolling;
enum { D_TRAY, D_COUNT, D_LOOKS, D_ROLL, D_PREV, D_NEXT, D_USE, D_BODY, D_INK, D_LETTER, D_SAVE, D_FEWER, D_MORE, D_SIDES };
static const uint8_t KIND[7] = { 4, 6, 8, 10, 12, 20, PERCENT };

static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static bool start(const void *saved, size_t n)
{
    const uint8_t *d = dice_bin;
    if (u32(d + 4) != DICE_FONTS || u32(d + 8) != DICE_IMGS || !dice_init(d, os->alloc)) return false;
    for (int i = 0; i < DICE_FONTS; i++) {
        const uint8_t *h = d + 16 + i * 20;
        font[i] = os->add_font(u32(h), u32(h + 4), (const glyph_t *)(d + u32(h + 8)), u32(h + 12), (const kern_t *)(d + u32(h + 16)), d);
    }
    for (int i = 0; i < DICE_IMGS; i++) {
        const uint8_t *h = d + 16 + DICE_FONTS * 20 + i * 8;
        sign_[i] = os->add_picture(h[0], h[2], 0, d + u32(h + 4));
    }
    if (n == sizeof dice) {
        dice_set_t s;
        bool kind = false;
        memcpy(&s, saved, sizeof s);
        for (int i = 0; i < 7; i++) kind |= s.sides == KIND[i];
        if (kind && s.theme < DICE_THEMES && s.count && s.count <= MAX_DICE && s.body < DICE_BODIES && s.ink < DICE_INKS && s.letters < DICE_LETTERS) dice = s;
    }
    dice_use(&dice);
    return true;
}
static void show(void) { page = ROLL; }
static bool back(void) { bool was = page != ROLL; page = ROLL; return was; }
static void scratch(void *mem) { dice_pool(mem); if (mem) dice_use(&dice); }
static dice_set_t seen(void) // what the picture shows
{
    dice_set_t d = dice;
    if (page == LOOKS) d.theme = peek;
    if (page == OWN) d.theme = 6;
    return d;
}
static bool idle(void) { dice_set_t s = seen(); return dice_bake(&s); }
static bool step(float dt, double ms)
{
    now_ms = ms;
    if (page == LOOKS || page == OWN) { turn += dt * .8f; if (turn > 12.566371f) turn -= 12.566371f; }
    bool moving = page == ROLL && dice_step(dt), roll = page == ROLL && dice_total() < 0;
    knock_t k[16];
    int n = dice_knocks(k, 16);
    if (roll && !rolling) os->sound_soon();
    rolling = roll;
    for (int i = 0; i < n; i++) os->knock(&k[i]);
    return moving;
}

/* ---------- screens ---------- */
static void sign(int id, int img, float cx, float cy) { os->stencil(id, sign_[img], cx, cy, WHITE, 1); }
static void text(int id, const char *s, float x, float y, int f, uint32_t c) { os->text(id, s, x, y, font[f], c, 1, ALIGN_MIDDLE); }
static void button(int id, float x, float y, float w, float h, float r, bool strong, const char *s, int f, int act)
{
    os->box(id, x, y, w, h, r, strong ? WHITE : BUTTON, 1);
    if (s) text(id + 1, s, x + w / 2, y + h / 2, f, strong ? 0 : WHITE);
    os->touch(x, y, w, h, act, TOUCH_TAP);
}
static void view_roll(void)
{
    char s[16];
    int t = dice_total();
    os->canvas(0, 0, 0, 0, SCR_W, TRAY_H);
    os->touch(0, 0, SCR_W, TRAY_H, D_TRAY, TOUCH_DRAG);
    os->print(s, sizeof s, dice.sides == PERCENT ? "d%%" : "%dd%d", dice.count, dice.sides);
    button(1, 18, 336, 114, 88, 28, false, s, R30_5, D_COUNT);
    button(3, 236, 336, 114, 88, 28, false, dice_theme(dice.theme), R26_5, D_LOOKS);
    if (t < 0) strcpy(s, "\3"); else os->print(s, sizeof s, "%d", t);
    text(5, s, SCR_W / 2, 380, t > 99 ? R48_7 : R60_7, WHITE);
}
static void view_looks(void)
{
    char s[28];
    os->canvas(10, 172, 98, 29, 172, 172);
    button(11, 18, 35, 72, 160, 28, false, 0, 0, D_PREV); sign(12, DI_PREV, 54, 115);
    button(13, 278, 35, 72, 160, 28, false, 0, 0, D_NEXT); sign(14, DI_NEXT, 314, 115);
    text(15, peek == 6 ? "Your own" : dice_theme(peek), SCR_W / 2, 241, R44_7, WHITE);
    os->print(s, sizeof s, "%d of %d", peek + 1, DICE_THEMES);
    text(16, s, SCR_W / 2, 296, R26_5, 0xb9b9c2);
    button(17, 18, 336, 96, 88, 28, false, 0, 0, D_ROLL); sign(18, DI_CLOSE, 66, 380);
    button(19, 126, 336, 224, 88, 28, true, peek == 6 ? "Design it" : "Use", R32_7, D_USE);
}
static void view_own(void)
{
    static const char *const N[3] = { "Die", "Ink", "Font" };
    os->canvas(30, 184, 92, 18, 184, 184);
    for (int i = 0; i < 3; i++) {
        float x = 18 + i * 114, round = i ? 22 : 12;
        button(31 + i * 5, x, 210, 104, 112, 26, false, 0, 0, D_BODY + i);
        if (i < 2) { os->box(32 + i * 5, x + 30, 224.5f, 44, 44, round, WHITE, 1); os->box(33 + i * 5, x + 32, 226.5f, 40, 40, round - 2, i ? dice_ink(dice.ink) : dice_body(dice.body), 1); }
        else sign(32 + i * 5, DI_FONT_SLAB + dice.letters, x + 52, 246);
        text(34 + i * 5, N[i], x + 52, 292, R26_5, WHITE);
    }
    button(50, 18, 336, 96, 88, 28, false, 0, 0, D_LOOKS); sign(51, DI_CLOSE, 66, 380);
    button(52, 126, 336, 224, 88, 28, true, "Save", R32_7, D_SAVE);
}
static void view_count(void)
{
    char s[8];
    const bool percent = dice.sides == PERCENT;
    for (int i = 0; i < 6; i++) { os->print(s, sizeof s, "d%d", KIND[i]); button(60 + i * 2, 18 + i % 4 * 85, 18 + i / 4 * 98, 77, 88, 26, dice.sides == KIND[i], s, R34_7, D_SIDES + i); }
    button(80, 188, 116, 162, 88, 26, percent, "Percentile", R26_5, D_SIDES + 6);
    button(77, 18, 336, 332, 88, 28, true, "Done", R32_7, D_ROLL);
    if (percent) { text(74, "1 to 100", SCR_W / 2, 270, R44_7, WHITE); return; } // always one die for the tens and one for the ones
    button(72, 18, 226, 104, 88, 26, false, 0, 0, D_FEWER); sign(73, DI_FEWER, 70, 270);
    os->print(s, sizeof s, "%d", dice.count);
    text(74, s, SCR_W / 2, 270, R60_7, WHITE);
    button(75, 246, 226, 104, 88, 26, false, 0, 0, D_MORE); sign(76, DI_MORE, 298, 270);
}
static void view(void)
{
    switch (page) {
    case ROLL: view_roll(); break;
    case LOOKS: view_looks(); break;
    case OWN: view_own(); break;
    case COUNT: view_count(); break;
    }
}
static void tap(int act)
{
    switch (act) {
    case D_TRAY: dice_toss(); return;
    case D_COUNT: page = COUNT; break;
    case D_LOOKS: if (page == ROLL) peek = dice.theme; page = LOOKS; break;
    case D_ROLL: page = ROLL; break;
    case D_PREV: peek = (peek + DICE_THEMES - 1) % DICE_THEMES; break;
    case D_NEXT: peek = (peek + 1) % DICE_THEMES; break;
    case D_USE: if (peek == 6) page = OWN; else { dice.theme = peek; page = ROLL; } break;
    case D_BODY: dice.body = (dice.body + 1) % DICE_BODIES; break;
    case D_INK: dice.ink = (dice.ink + 1) % DICE_INKS; break;
    case D_LETTER: dice.letters = (dice.letters + 1) % DICE_LETTERS; break;
    case D_SAVE: dice.theme = 6; page = ROLL; break;
    case D_FEWER: if (dice.count > 1) dice.count--; break;
    case D_MORE: if (dice.count < MAX_DICE) dice.count++; break;
    default: dice.sides = KIND[act - D_SIDES];
    }
    dice_use(&dice);
    os->save(&dice, sizeof dice);
}
static void drag(int act, float dx, float dy, bool end) { if (end) dice_let_go(); else dice_shake(dx, dy); } // the finger moves the tray
static bool wants_motion(void) { return page == ROLL; }
static bool motion(float gx, float gy, float gz, float dt) { return dice_motion(gx, gy, gz, dt); }
static int changed(int tag, rect_t *out)
{
    dice_set_t s = seen();
    float ms = (float)(now_ms - (int)(now_ms / 1e6) * 1e6);
    return dice_frame(&s, tag, tag ? turn : ms, out);
}
static void draw(int tag, uint16_t *px, int stride, rect_t c) { dice_draw(px, stride, c); }

const app_t *app_entry(const os_t *o)
{
    static const app_t app = { APP_API, start, show, scratch, idle, step, view, tap, drag, back, wants_motion, motion, changed, draw };
    os = o;
    return &app;
}
