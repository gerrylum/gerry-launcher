// Rooftop Rascal: the screens around the game, and the speed test. The rules are in game.c, the city in city.c, the drawing in r3d.c.
#include <string.h>
#include "scene.h"
APP_FILE(rascal_bin, "rascal.bin");

#define WHITE 0xFFFFFF
#define SOFT 0xc9cfe6
#define NIGHT 0x0a0c1e
static const os_t *os;
static struct { uint32_t best; uint8_t mark, mood, size, tex, glow, spare[3]; } saved = { 0, 0xA7, 0, SIZE_WIDE, 1, 1, { 0 } };
static enum { HOME, PLAY, TEST, TABLE } page;
static bool ready, pressed, record;
static int logo, run_no;
static float sound_in, my_x, my_y;
enum { A_PLAY, A_LOOK, A_TEST, A_USE, A_AGAIN, A_ROW };

/* ---------- the speed test: the game plays itself, once with each way of drawing ---------- */
#define WAYS 8
#define WARM_MS 400
#define TEST_MS 2500
typedef struct { opt_t o; const char *name; } way_t;
static const way_t WAY[WAYS] = {
    { { SIZE_FULL, true, true }, "Full" }, { { SIZE_FULL, true, false }, "Full, no glow" }, { { SIZE_FULL, false, false }, "Full, plain" },
    { { SIZE_WIDE, true, true }, "Mid" }, { { SIZE_WIDE, true, false }, "Mid, no glow" },
    { { SIZE_LOW, true, true }, "Low" }, { { SIZE_LOW, true, false }, "Low, no glow" }, { { SIZE_LOW, false, false }, "Low, plain" },
};
static const uint8_t LIKED[WAYS] = { 0, 3, 1, 4, 5, 6, 2, 7 }; // the nicest first
static struct { int way, frames, pick; double since, last; float worst, shapes, pixels; struct { float fps, worst, shapes, pixels; } got[WAYS]; } test;

static void use_saved(void) { opt = (opt_t){ saved.size, saved.tex, saved.glow }; }
static void keep(void) { os->save(&saved, sizeof saved); }
static void home(void) { page = HOME; use_saved(); G.immortal = false; game_reset(++run_no * 7919u + 5); G.state = TITLE; }
static void test_way(int w) { test.way = w; test.frames = 0; test.since = test.last = 0; test.worst = test.shapes = test.pixels = 0; opt = WAY[w].o; G.immortal = true; game_reset(21); }
static void test_frame(double ms)
{
    if (!test.since) test.since = ms + WARM_MS; // the first pictures do not count
    if (ms < test.since) return;
    if (!test.last) { test.last = test.since = ms; return; }
    float s, p;
    int n;
    r3d_took(&s, &p, &n);
    test.frames++; test.shapes += s; test.pixels += p;
    test.worst = MAX(test.worst, (float)(ms - test.last));
    test.last = ms;
    const float all = (float)(ms - test.since);
    if (all < TEST_MS) return;
    char line[100];
    const int w = test.way, f = test.frames;
    test.got[w].fps = f * 1000 / all; test.got[w].worst = test.worst; test.got[w].shapes = test.shapes / f; test.got[w].pixels = test.pixels / f;
    #define TENTHS(v) (int)(v), (int)((v) * 10) % 10
    os->print(line, sizeof line, "rascal: %s: %d.%d fps, slowest %d.%d ms, shapes %d.%d ms, pixels %d.%d ms", WAY[w].name, TENTHS(test.got[w].fps), TENTHS(test.got[w].worst), TENTHS(test.got[w].shapes), TENTHS(test.got[w].pixels));
    os->log(line);
    if (w + 1 < WAYS) { test_way(w + 1); return; }
    test.pick = -1;
    for (int i = 0; i < WAYS && test.pick < 0; i++) if (test.got[LIKED[i]].fps >= 37) test.pick = LIKED[i];
    if (test.pick < 0) { test.pick = 0; for (int i = 1; i < WAYS; i++) if (test.got[i].fps > test.got[test.pick].fps) test.pick = i; }
    G.immortal = false; G.state = TITLE; page = TABLE;
}

/* ---------- what the launcher calls ---------- */
static bool start(const void *was, size_t n)
{
    int w, h;
    const uint8_t *alpha;
    if (!scene_init(rascal_bin, os->alloc)) return false;
    const uint16_t *rgb = scene_logo(&w, &h, &alpha);
    logo = os->add_picture(w, h, rgb, alpha);
    if (n == sizeof saved) {
        typeof(saved) s;
        memcpy(&s, was, sizeof s);
        if (s.mark == saved.mark && s.mood < MOODS && s.size < SIZES && s.tex < 2 && s.glow < 2) saved = s;
    }
    scene_mood(saved.mood);
    home();
    return true;
}
static void show(void) { home(); }
static void scratch(void *mem) { ready = mem && r3d_memory(mem, APP_SCRATCH); }
static bool back(void) { const bool was = page != HOME; home(); return was; }
static void knock(float speed, float pitch, bool sharp) { const knock_t k = { speed, 0, pitch, sharp }; os->knock(&k); }
static bool step(float dt, double ms)
{
    if (dt > .05f) dt = .05f;
    if (page == TEST) { test_frame(ms); if (page == TEST) game_auto(); }
    const int was = G.state;
    game_step(dt / 2); game_step(dt / 2);
    if (page == PLAY && G.state == RUN && (sound_in -= dt) < 0) { sound_in = 1; os->sound_soon(); }
    if (page == PLAY) {
        if (G.heard.bonk) knock(14, 1, false);
        else if (G.heard.land) knock(2.5f, 1.3f, false);
        if (G.heard.crack) knock(16, 1.7f, true);
        if (G.heard.fish) knock(5, 2.4f, true);
    }
    memset(&G.heard, 0, sizeof G.heard);
    if (page == PLAY && was == RUN && G.state == FALL) { record = (uint32_t)game_score() > saved.best; if (record) { saved.best = game_score(); keep(); } }
    return true;
}
static void text(int id, const char *s, float x, float y, int font, uint32_t c, int align) // with a shadow, to read it on the picture
{
    os->text(id, s, x + 1, y + 2, font, NIGHT, .7f, align);
    os->text(id + 1, s, x, y, font, c, 1, align);
}
static void button(int id, bool right, bool strong, const char *s, int act) // at the bottom, one on each side. All of that quarter takes the finger, so that a near miss counts too
{
    const float x = right ? SCR_W / 2 + 6 : 14, w = SCR_W / 2 - 20;
    os->box(id, x, 360, w, 68, 28, strong ? 0xFFB347 : NIGHT, strong ? 1 : .72f);
    os->text(id + 1, s, x + w / 2, 394, FONT_22_6, strong ? 0x2a1405 : WHITE, 1, ALIGN_MIDDLE);
    os->touch(right ? SCR_W / 2 : 0, 334, SCR_W / 2, SCR_H - 334, act, TOUCH_TAP);
}
static void view_table(void)
{
    static const char *const H[4] = { "fps", "max", "shape", "paint" };
    static const int X[4] = { 176, 232, 294, 352 };
    char s[32];
    os->box(10, 0, 0, SCR_W, SCR_H, 0, NIGHT, 1);
    os->text(11, "Speed test", SCR_W / 2, 24, FONT_24_6, WHITE, 1, ALIGN_MIDDLE);
    for (int i = 0; i < 4; i++) os->text(12 + i, H[i], X[i], 54, FONT_20_5, SOFT, 1, ALIGN_RIGHT);
    for (int i = 0; i < WAYS; i++) {
        const float y = 86 + i * 33, v[4] = { test.got[i].fps, test.got[i].worst, test.got[i].shapes, test.got[i].pixels };
        const bool on = i == test.pick;
        if (on) os->box(20 + i * 6, 6, y - 16, SCR_W - 12, 32, 12, 0xFFB347, 1);
        os->text(21 + i * 6, WAY[i].name, 14, y, FONT_20_5, on ? 0x2a1405 : WHITE, 1, ALIGN_LEFT);
        for (int j = 0; j < 4; j++) { if (v[j] < 9.95f) os->print(s, sizeof s, "%d.%d", (int)(v[j] + .05f), (int)((v[j] + .05f) * 10) % 10); else os->print(s, sizeof s, "%d", (int)(v[j] + .5f)); os->text(22 + i * 6 + j, s, X[j], y, FONT_20_5, on ? 0x2a1405 : WHITE, 1, ALIGN_RIGHT); }
        os->touch(0, y - 16, SCR_W, 33, A_ROW + i, TOUCH_TAP);
    }
    os->text(80, "in ms", 14, 54, FONT_20_5, SOFT, 1, ALIGN_LEFT);
    button(82, false, false, "Again", A_AGAIN);
    button(84, true, true, "Use this", A_USE);
}
static void view(void)
{
    char s[48];
    if (page == TABLE) { view_table(); return; }
    os->canvas(0, 0, 0, 0, SCR_W, SCR_H);
    switch (page) {
    case HOME:
        os->touch(0, 0, SCR_W, SCR_H, A_PLAY, TOUCH_TAP);
        os->picture(1, logo, SCR_W / 2, 66, 1);
        if (saved.best) { os->print(s, sizeof s, "Best %u", (unsigned)saved.best); text(2, s, SCR_W / 2, 122, FONT_22_6, WHITE, ALIGN_MIDDLE); }
        button(8, false, false, scene_name(saved.mood), A_LOOK);
        button(10, true, false, "Speed test", A_TEST);
        break;
    case PLAY:
        os->touch(0, 0, SCR_W, SCR_H, A_PLAY, G.state == OVER ? TOUCH_TAP : TOUCH_DRAG); // between runs a swipe up from the bottom leaves the game, as everywhere else
        if (G.state != OVER) {
            os->touch(0, 0, 0, 0, A_PLAY, TOUCH_ALL);
            os->print(s, sizeof s, "%d m", game_metres()); text(1, s, 24, 28, FONT_26_6, WHITE, ALIGN_LEFT);
            os->print(s, sizeof s, "%d fish", G.fish); text(3, s, SCR_W - 24, 28, FONT_26_6, WHITE, ALIGN_RIGHT);
            break;
        }
        os->box(7, 24, 12, 320, 148, 30, NIGHT, .55f);
        text(1, record ? "New best!" : G.bonk ? "Bonk!" : "Whoops!", SCR_W / 2, 38, FONT_30_7, 0xFFB347, ALIGN_MIDDLE);
        os->print(s, sizeof s, "%d", game_score()); text(3, s, SCR_W / 2, 86, FONT_68_6, WHITE, ALIGN_MIDDLE);
        os->print(s, sizeof s, "%d m, %d fish, best %u", game_metres(), G.fish, (unsigned)saved.best); text(5, s, SCR_W / 2, 136, FONT_22_6, WHITE, ALIGN_MIDDLE);
        os->box(8, 94, 388, 180, 46, 23, 0xFFB347, 1); os->text(9, "Run again", SCR_W / 2, 411, FONT_22_6, 0x2a1405, 1, ALIGN_MIDDLE);
        break;
    default:
        os->print(s, sizeof s, "Speed test, %d of %d", test.way + 1, WAYS); text(1, s, SCR_W / 2, 28, FONT_22_6, WHITE, ALIGN_MIDDLE);
        text(3, WAY[test.way].name, SCR_W / 2, 58, FONT_26_6, 0xFFB347, ALIGN_MIDDLE);
        if (test.way) { os->print(s, sizeof s, "%s: %d fps", WAY[test.way - 1].name, (int)(test.got[test.way - 1].fps + .5f)); text(5, s, SCR_W / 2, 90, FONT_22_6, WHITE, ALIGN_MIDDLE); }
    }
}
static void play(void) { page = PLAY; game_start(); sound_in = 0; }
static void tap(int act)
{
    switch (act) {
    case A_PLAY:
        if (page == HOME || G.state == OVER) { if (page == HOME || G.dead > .35f) play(); }
        else game_jump();
        break;
    case A_LOOK: saved.mood = (saved.mood + 1) % MOODS; scene_mood(saved.mood); keep(); break;
    case A_TEST: case A_AGAIN: page = TEST; test_way(0); break;
    case A_USE: saved.size = WAY[test.pick].o.size; saved.tex = WAY[test.pick].o.tex; saved.glow = WAY[test.pick].o.glow; keep(); home(); break;
    default: if (act >= A_ROW && act < A_ROW + WAYS) test.pick = act - A_ROW;
    }
}
static void drag(int act, float dx, float dy, bool end) // one move for each swipe
{
    if (end) { my_x = my_y = 0; pressed = false; return; }
    if (pressed || page != PLAY) return;
    my_x += dx; my_y += dy;
    if (fabs1(my_x) < 12 && fabs1(my_y) < 12) return;
    pressed = true;
    if (fabs1(my_x) > fabs1(my_y)) game_move(my_x > 0 ? 1 : -1); else if (my_y > 0) game_down(); else game_jump();
}
static int changed(int tag, rect_t *out)
{
    if (ready) scene_draw();
    out[0] = (rect_t){ 0, 0, SCR_W, SCR_H };
    return 1;
}
static void draw(int tag, uint16_t *px, int stride, rect_t c)
{
    if (ready) { r3d_draw(px, stride, c); return; }
    for (int y = c.y0; y < c.y1; y++) memset(px + y * stride + c.x0, 0, (c.x1 - c.x0) * 2);
}

const app_t *app_entry(const os_t *o)
{
    static const app_t app = { APP_API, start, show, scratch, 0, step, view, tap, drag, back, 0, 0, changed, draw };
    os = o;
    return &app;
}
