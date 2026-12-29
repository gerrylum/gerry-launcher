// The smallest useful app: counts taps, remembers the count, and turns a ring. Copy this folder to start a new app.
#include <string.h>
#include "app.h"

static const os_t *os;
static int count;
static float angle;
enum { COUNT, RESET };

static bool start(const void *saved, size_t n)
{
    if (n == sizeof count) memcpy(&count, saved, n);
    return true;
}
static bool step(float dt, double ms)
{
    float want = (count % 12) / 12.f, d = want - angle;
    if (d < .002f && d > -.002f) { angle = want; return false; }
    angle += d * (dt * 10 < 1 ? dt * 10 : 1);
    return true; // still moving
}
static void view(void) // the launcher has already drawn the glass, the name and the clock
{
    char s[16];
    os->ring(0, SCR_W / 2, 210, 100, 8, 1, 0xFFFFFF, .15f);
    os->ring(1, SCR_W / 2, 210, 100, 8, angle, 0x78C8FF, 1);
    os->print(s, sizeof s, "%d", count);
    os->text(2, s, SCR_W / 2, 208, FONT_68_6, 0xFFFFFF, 1, ALIGN_MIDDLE);
    os->touch(60, 90, 248, 240, COUNT, TOUCH_TAP);
    os->box(3, 114, 350, 140, 50, 25, 0xFFFFFF, .16f);
    os->text(4, "Start over", SCR_W / 2, 375, FONT_21_6, 0xFFFFFF, 1, ALIGN_MIDDLE);
    os->touch(104, 342, 160, 66, RESET, TOUCH_TAP);
}
static void tap(int action)
{
    count = action == RESET ? 0 : count + 1;
    os->save(&count, sizeof count);
}

const app_t *app_entry(const os_t *o)
{
    static const app_t app = { .api = APP_API, .start = start, .step = step, .view = view, .tap = tap };
    os = o;
    return &app;
}
