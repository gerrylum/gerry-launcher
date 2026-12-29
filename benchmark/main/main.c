// Glass launcher benchmark for the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2.
// Replays frames recorded from the browser mockup and times drawing and display transfer.
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "panel.h"

extern const uint8_t trace_start[] asm("_binary_trace_bin_start"), trace_end[] asm("_binary_trace_bin_end");
#define LENS_PX 28000
#define MAX_STRIPS 192
#define MAX_CUTS 96
#define FRAME_US 16667
static const char *TAG = "bench";

static trace_t trace;
static asset_t assets[700];
static scene_t scene;
static uint16_t *buf[NBUF], *lens_buf, *ui; // ui is a full-screen page in PSRAM

/* ---------- frame pipeline: one or two cores draw strips, DMA sends them in order ---------- */
static struct { frame_t f; strip_t strip[MAX_STRIPS]; int n, lens_strips, workers; bool page; atomic_int next, band; } job;
static SemaphoreHandle_t go[2], done, lens_done[2], drawn[NBUF];
static uint32_t work_us[2];
static tint_t tint[2];
#define LENS_BANDS 10
static uint8_t frame_mem[8192] __attribute__((aligned(4)));

static void worker(void *arg)
{
    const int me = (int)arg;
    for (;;) {
        xSemaphoreTake(go[me], portMAX_DELAY);
        int64_t t0 = esp_timer_get_time();
        uint32_t us = 0;
        const frame_t *f = &job.f;
        if (!job.page && f->lens) { // draw what lies under the lens first, split between the cores
            rect_t b = lens_box(f->lens);
            int w = b.x1 - b.x0, h = b.y1 - b.y0;
            for (int k; (k = atomic_fetch_add(&job.band, 1)) < LENS_BANDS;) { // small bands, so both finish together
                int y0 = h * k / LENS_BANDS, y1 = h * (k + 1) / LENS_BANDS;
                strip_t s = { lens_buf + y0 * w, w, { b.x0, b.y0 + y0, b.x1, b.y0 + y1 } };
                if (y1 > y0) compose(&scene, f, &s, &tint[me]);
            }
            us += esp_timer_get_time() - t0;
            if (job.workers == 2) { xSemaphoreGive(lens_done[me]); xSemaphoreTake(lens_done[!me], portMAX_DELAY); }
        }
        for (int i; (i = atomic_fetch_add(&job.next, 1)) < job.n;) { // whichever core is free takes the next strip
            int slot = i % NBUF;
            panel_wait_free(slot);
            t0 = esp_timer_get_time();
            strip_t *s = &job.strip[i];
            s->px = buf[slot];
            if (job.page) for (int y = s->r.y0; y < s->r.y1; y++) memcpy(s->px + (y - s->r.y0) * s->stride, ui + y * SCR_W + s->r.x0, s->stride * 2);
            else if (i < job.lens_strips) { uint32_t c = esp_cpu_get_cycle_count(); draw_lens(f, lens_buf, s); tint[me].cyc[T_LENS] += esp_cpu_get_cycle_count() - c; }
            else compose(&scene, f, s, &tint[me]);
            uint32_t c = esp_cpu_get_cycle_count();
            swap_bytes(s->px, s->stride * (s->r.y1 - s->r.y0));
            tint[me].cyc[T_SWAP] += esp_cpu_get_cycle_count() - c;
            us += esp_timer_get_time() - t0;
            xSemaphoreGive(drawn[slot]);
        }
        work_us[me] = us;
        xSemaphoreGive(done);
    }
}

typedef struct { uint32_t total, draw, bus; } cost_t; // us; draw is the busier core
static cost_t show(int workers)
{
    int64_t t0 = esp_timer_get_time();
    job.workers = workers;
    job.n = job.lens_strips = 0;
    atomic_store(&job.next, 0);
    atomic_store(&job.band, 0);
    memset(tint[0].cyc, 0, sizeof tint[0].cyc);
    memset(tint[1].cyc, 0, sizeof tint[1].cyc);
    static rect_t cuts[MAX_CUTS];
    const rect_t *rects = job.f.rects;
    int nrects = job.f.nrects;
    bool lens = !job.page && job.f.lens;
    if (lens) { nrects = cut_lens(&job.f, cuts, MAX_CUTS); rects = cuts; } // so nothing under the lens is drawn twice
    configASSERT(nrects < MAX_CUTS);
    for (int i = 0; i < nrects; i++) {
        rect_t r = rects[i];
        int w = r.x1 - r.x0, h = (STRIP_PX / w) & ~1;
        for (int y = r.y0; y < r.y1; y += h) {
            configASSERT(job.n < MAX_STRIPS);
            job.strip[job.n++] = (strip_t){ 0, w, { r.x0, y, r.x1, y + h < r.y1 ? y + h : r.y1 } };
        }
        if (lens && i == 0) job.lens_strips = job.n;
    }
    panel_begin();
    work_us[0] = work_us[1] = 0;
    for (int i = 0; i < workers; i++) xSemaphoreGive(go[i]);
    for (int i = 0; i < job.n; i++) {
        xSemaphoreTake(drawn[i % NBUF], portMAX_DELAY);
        panel_send(i % NBUF, &job.strip[i].r, job.strip[i].px);
    }
    for (int i = 0; i < workers; i++) xSemaphoreTake(done, portMAX_DELAY);
    cost_t c = { .bus = panel_end() };
    c.total = esp_timer_get_time() - t0;
    c.draw = work_us[0] > work_us[1] ? work_us[0] : work_us[1];
    return c;
}

// The recording sits in PSRAM. A launcher would keep its display list in internal RAM, so copy it there.
static const uint8_t *load_frame(const uint8_t *p)
{
    const uint8_t *next = trace_next(p, &job.f);
    configASSERT(next - p <= sizeof frame_mem);
    memcpy(frame_mem, p, next - p);
    trace_next(frame_mem, &job.f);
    job.page = false;
    return next;
}

/* ---------- on-screen text ---------- */
static int text(int x, int y, const char *s, bool big, uint8_t r, uint8_t g, uint8_t b, int align) // align 0 left, 1 right
{
    int first = big ? trace.font_big : trace.font_small, w = 0;
    for (const char *c = s; *c; c++) w += assets[first + *c - 32].w - 4;
    if (align) x -= w;
    strip_t d = { ui, SCR_W, { 0, 0, SCR_W, SCR_H } };
    tint_t t = { 0 };
    for (const char *c = s; *c; c++) {
        const asset_t *a = &assets[first + *c - 32];
        op_t o = { .type = OP_MASK, .alpha = 255, .r = r, .g = g, .bl = b, .asset = first + *c - 32, .p = { (x - 2) * 2, (y - a->h / 2) * 2 } };
        o.b = (rect_t){ x - 2 < 0 ? 0 : x - 2, y - a->h / 2, x - 2 + a->w > SCR_W ? SCR_W : x - 2 + a->w, y - a->h / 2 + a->h };
        if (o.b.y0 >= 0 && o.b.y1 <= SCR_H) draw_op(&scene, &job.f, &o, &d, &t);
        x += a->w - 4;
    }
    return w;
}
static void page_clear(void) { memset(ui, 0, SCR_W * SCR_H * 2); }
static void page_show(void)
{
    static const rect_t all = { 0, 0, SCR_W, SCR_H };
    job.f = (frame_t){ .rects = &all, .nrects = 1 };
    job.page = true;
    show(1);
}
static void message(const char *a, const char *b)
{
    page_clear();
    text(34, 200, a, true, 255, 255, 255, 0);
    text(34, 240, b, false, 150, 190, 205, 0);
    page_show();
}

// Tinted wallpapers, corner lighting and lit digits, worked out once for everything in the recording.
static void *psram(size_t n) { return heap_caps_aligned_alloc(64, n, MALLOC_CAP_SPIRAM); }
static bool prepare_all(void)
{
    int64_t t0 = esp_timer_get_time();
    for (int g = 0; g < trace.ngest; g++) {
        const uint8_t *p; int nf;
        trace_gesture(&trace, g, &p, &nf);
        while (nf--) {
            frame_t f;
            p = trace_next(p, &f);
            if (!prepare(&scene, &f, psram)) return false;
        }
    }
    printf("PREPARE,%d colours,%d corners,%d edges,%d digits,%.0f ms,PSRAM left %u KB\n", scene.nfrost, scene.ncorner, scene.nside, scene.ndigit,
           (esp_timer_get_time() - t0) / 1e3, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >> 10));
    return true;
}

/* ---------- cost per pixel ---------- */
enum { M_WALL, M_FROST, M_EDGE, M_CORNER, M_SOLID, M_BLEND, M_TEXT, M_ICON, M_DIGIT, M_LENS, M_SWAP, M_COUNT };
static const char *const MNAME[M_COUNT] = { "Wallpaper copy", "Frosted glass", "Glass edge", "Glass corner", "Solid fill", "Blended fill", "Text", "Icon", "Digits, tilting", "Finger lens", "Byte swap" };
static float cyc[M_COUNT];

static int find_asset(int kind) // 0 mask, 1 image with bilinear source size, 2 glass digit
{
    for (int i = 0; i < trace.nassets; i++) {
        const asset_t *a = &assets[i];
        if (kind == 2 ? a->nx != 0 : kind == 1 ? a->rgb && a->w == 74 : 0) return i;
    }
    return trace.font_big + 'M' - 32;
}
static uint32_t drawn_px(const asset_t *a) // visible pixels in the rows that fit one strip
{
    uint32_t n = 0;
    int rows = a->h < STRIP_PX / a->w ? a->h : STRIP_PX / a->w;
    for (int i = 0; i < a->w * rows; i++) n += a->a[i] != 0;
    return n;
}

static void measure_pixels(void)
{
    static tint_t tint;
    frame_t f = { .lx = scene.lx, .ly = scene.ly };
    for (int k = 0; k < M_COUNT; k++) {
        uint64_t cycles = 0, px = 0;
        op_t o = { .b = { 0, 0, SCR_W, SCR_H }, .r = 10, .g = 13, .bl = 20, .alpha = 107 };
        uint32_t per = 0;
        int id = 0, x0 = 0, w = SCR_W;
        if (k == M_FROST) { o.type = OP_GLASS; int16_t p[] = { -200, -200, SCR_W * 2 + 400, SCR_H * 2 + 400, 80 }; memcpy(o.p, p, 10); }
        if (k == M_EDGE) { o.type = OP_GLASS; x0 = 100; w = 32; int16_t p[] = { 200, -200, 64, SCR_H * 2 + 400, 32 }; memcpy(o.p, p, 10); }
        if (k == M_SOLID || k == M_BLEND) { o.type = OP_RR; o.alpha = k == M_SOLID ? 255 : 128; int16_t p[] = { -200, -200, SCR_W * 2 + 400, SCR_H * 2 + 400, 0 }; memcpy(o.p, p, 10); }
        if (k == M_TEXT || k == M_DIGIT) { id = find_asset(k == M_DIGIT ? 2 : 0); o.type = k == M_DIGIT ? OP_GLYPH : OP_MASK; o.alpha = 255; o.asset = id; per = drawn_px(&assets[id]); w = assets[id].w; }
        if (k == M_ICON) { id = find_asset(1); o.type = OP_BLIT; o.alpha = 255; o.asset = id; w = 74; per = drawn_px(&assets[id]); }
        if (k == M_CORNER) { // a disc with the cards' 38 px corners
            o.type = OP_GLASS;
            w = 76;
            for (int i = 0; i < scene.ncorner; i++) if (scene.corner[i]->R == 38) for (int j = 0; j < 38; j++) per += 4 * scene.corner[i]->n[j];
        }
        if (k == M_LENS) w = 118;
        for (int rep = 0; rep < 11; rep++) {
            int y = rep * 20, h = 20;
            rect_t r = { x0, y, x0 + w, y + h };
            lens_t L = { { 0, 0, 118, 118 }, 59, 59, 58, 58, 1 };
            if (k == M_TEXT || k == M_DIGIT) { h = assets[id].h; y = rep * 20; r = (rect_t){ 40 * (rep & 3), y, 40 * (rep & 3) + w, y + h }; o.p[0] = r.x0 * 2; o.p[1] = y * 2; }
            if (k == M_ICON) { r = (rect_t){ rep * 20, y & ~63, rep * 20 + w, (y & ~63) + 74 }; if (r.y1 > SCR_H) continue; o.p[0] = r.x0 * 2; o.p[1] = r.y0 * 2; }
            if (k == M_CORNER) { r = (rect_t){ rep * 26, y, rep * 26 + 76, y + 76 }; int16_t p[] = { r.x0 * 2, y * 2, 152, 152, 76 }; memcpy(o.p, p, 10); }
            if (k == M_LENS) { r = (rect_t){ 0, 0, 118, 60 }; f.lens = &L; per = 5400; }
            if ((r.x1 - r.x0) * (r.y1 - r.y0) > STRIP_PX) r.y1 = r.y0 + STRIP_PX / (r.x1 - r.x0);
            o.b = r;
            strip_t s = { buf[0], r.x1 - r.x0, r };
            uint32_t area = (r.x1 - r.x0) * (r.y1 - r.y0), t0 = esp_cpu_get_cycle_count();
            if (k == M_WALL) draw_wall(&scene, &s);
            else if (k == M_SWAP) swap_bytes(s.px, area);
            else if (k == M_LENS) draw_lens(&f, lens_buf, &s);
            else draw_op(&scene, &f, &o, &s, &tint);
            uint32_t c = esp_cpu_get_cycle_count() - t0;
            if (rep == 0) continue; // warm-up
            cycles += c;
            px += per ? per : area;
        }
        cyc[k] = px ? (float)cycles / px : 0;
        printf("PIXEL,%s,%.1f\n", MNAME[k], cyc[k]);
        vTaskDelay(1);
    }
}

/* ---------- gestures ---------- */
#define MODES 4
static const struct { int mhz, cores; } MODE[MODES] = { { 40, 1 }, { 40, 2 }, { 80, 1 }, { 80, 2 } };
#define MAXG 12
static struct { float fps, avg, worst, draw, bus; int slow, n; } res[MAXG][MODES];
static float full_ms[2];
static float part[MAXG][T_COUNT + 1]; // slowest frame with one core at 80 MHz, ms per kind of drawing, then the total

static void measure_gesture(int g, int m)
{
    const uint8_t *p;
    int n;
    const char *name = trace_gesture(&trace, g, &p, &n);
    double sum = 0, capped = 0, draw = 0, bus = 0;
    uint32_t worst = 0;
    int slow = 0;
    for (int i = 0; i < n; i++) {
        p = load_frame(p);
        cost_t c = show(MODE[m].cores);
        if (i == 0) continue; // the first frame only sets up the screen
        sum += c.total; draw += c.draw; bus += c.bus;
        capped += c.total > FRAME_US ? c.total : FRAME_US;
        if (c.total > worst) {
            worst = c.total;
            if (MODE[m].cores == 1 && MODE[m].mhz == 80) {
                for (int k = 0; k < T_COUNT; k++) part[g][k] = tint[0].cyc[k] / 240e3f;
                part[g][T_COUNT] = c.total / 1e3f;
            }
        }
        slow += c.total > FRAME_US;
    }
    n--;
    res[g][m].fps = 1e6 * n / capped; res[g][m].avg = sum / n / 1e3; res[g][m].worst = worst / 1e3;
    res[g][m].draw = draw / n / 1e3; res[g][m].bus = bus / n / 1e3; res[g][m].slow = slow; res[g][m].n = n;
    printf("GESTURE,%s,%d MHz,%d core,fps %.1f,avg %.2f ms,worst %.2f ms,draw %.2f ms,bus %.2f ms,over budget %d/%d\n",
           name, MODE[m].mhz, MODE[m].cores, res[g][m].fps, res[g][m].avg, res[g][m].worst, res[g][m].draw, res[g][m].bus, slow, n);
}

static void print_all(void)
{
    printf("\n=== Glass benchmark results (ESP32-S3 at 240 MHz, V2 display) ===\n");
    for (int k = 0; k < M_COUNT; k++) printf("PIXEL,%s,%.1f\n", MNAME[k], cyc[k]);
    for (int i = 0; i < 2; i++) printf("FULLSCREEN,%d MHz,%.2f ms\n", i ? 80 : 40, full_ms[i]);
    for (int g = 0; g < trace.ngest; g++) for (int m = 0; m < MODES; m++) {
        const uint8_t *p; int n;
        printf("GESTURE,%s,%d,%d,%.1f,%.2f,%.2f,%.2f,%.2f,%d,%d\n", trace_gesture(&trace, g, &p, &n), MODE[m].mhz, MODE[m].cores,
               res[g][m].fps, res[g][m].avg, res[g][m].worst, res[g][m].draw, res[g][m].bus, res[g][m].slow, res[g][m].n);
    }
    for (int g = 0; g < trace.ngest; g++) {
        const uint8_t *p; int n;
        printf("PARTS,%s,glass %.2f,fill %.2f,text %.2f,icon %.2f,sprite %.2f,digits %.2f,wall %.2f,lens %.2f,swap %.2f,total %.2f\n", trace_gesture(&trace, g, &p, &n),
               part[g][0], part[g][1], part[g][2], part[g][3], part[g][4], part[g][5], part[g][6], part[g][7], part[g][8], part[g][9]);
    }
    printf("=== end ===\n");
}

static void table(bool worst)
{
    char s[24];
    page_clear();
    text(34, 40, worst ? "Worst frame, ms" : "Frames per second", true, 255, 255, 255, 0);
    text(254, 80, "40 MHz", false, 150, 190, 205, 1);
    text(350, 80, "80 MHz", false, 150, 190, 205, 1);
    text(14, 106, "CPU cores", false, 110, 140, 155, 0);
    for (int m = 0; m < MODES; m++) text(206 + m * 48, 106, MODE[m].cores == 1 ? "1" : "2", false, 110, 140, 155, 1);
    for (int g = 0; g < trace.ngest; g++) {
        const uint8_t *p; int n, y = 140 + g * 32;
        text(14, y, trace_gesture(&trace, g, &p, &n), false, 255, 255, 255, 0);
        for (int m = 0; m < MODES; m++) {
            float v = worst ? res[g][m].worst : res[g][m].fps;
            bool ok = worst ? v <= FRAME_US / 1e3f : v >= 59.5f;
            snprintf(s, sizeof s, "%.0f", v);
            text(206 + m * 48, y, s, false, ok ? 110 : 255, ok ? 235 : 170, ok ? 180 : 90, 1);
        }
    }
    text(34, 420, "Tap for the next page", false, 110, 140, 155, 0);
    page_show();
}
static void table_pixels(void)
{
    char s[24];
    page_clear();
    text(34, 40, "CPU cycles per pixel", true, 255, 255, 255, 0);
    for (int k = 0; k < M_COUNT; k++) {
        text(34, 84 + k * 27, MNAME[k], false, 255, 255, 255, 0);
        snprintf(s, sizeof s, "%.1f", cyc[k]);
        text(334, 84 + k * 27, s, false, 110, 235, 180, 1);
    }
    snprintf(s, sizeof s, "%.1f / %.1f ms", full_ms[0], full_ms[1]);
    text(34, 385, "Full screen", false, 255, 255, 255, 0);
    text(334, 385, s, false, 110, 235, 180, 1);
    text(34, 420, "Tap for the next page", false, 110, 140, 155, 0);
    page_show();
}

static void table_parts(void)
{
    static const int G[5] = { 1, 3, 4, 5, 6 };
    static const char *const H[5] = { "Up", "Down", "Ctrl", "Open", "Leave" }, *const N[9] = { "Glass", "Fills", "Text", "Icons", "Digits", "Wall", "Lens", "Other", "Total" };
    char s[24];
    page_clear();
    text(34, 40, "Slowest frame, ms", true, 255, 255, 255, 0);
    text(34, 72, "One core, 80 MHz", false, 110, 140, 155, 0);
    for (int i = 0; i < 5; i++) {
        const float *q = part[G[i]];
        float v[9] = { q[OP_GLASS], q[OP_RR], q[OP_MASK], q[OP_BLIT] + q[OP_SPRITE], q[OP_GLYPH], q[T_WALL], q[T_LENS], 0, q[T_COUNT] };
        v[7] = v[8];
        for (int k = 0; k < 7; k++) v[7] -= v[k];
        text(116 + i * 60, 104, H[i], false, 110, 140, 155, 1);
        for (int k = 0; k < 9; k++) {
            if (!i) text(14, 136 + k * 30, N[k], false, 255, 255, 255, 0);
            snprintf(s, sizeof s, "%.1f", v[k]);
            text(116 + i * 60, 136 + k * 30, s, false, 110, 235, 180, 1);
        }
    }
    text(34, 420, "Tap for the next page", false, 110, 140, 155, 0);
    page_show();
}

// The vector code must give exactly the same pixels as the plain code, wherever the data sits.
static int vector_check(void)
{
    static uint16_t a[80], b[80], o1[80], o2[80];
    uint32_t seed = 1;
    int bad = 0;
    for (int t = 0; t < 3000; t++) {
        for (int i = 0; i < 80; i++) { seed = seed * 1664525 + 1013904223; a[i] = seed >> 16; b[i] = seed >> 9; o1[i] = o2[i] = seed >> 5; }
        if (t % 50 == 0) memset(a, 0xFF, sizeof a), memset(b, 0xFF, sizeof b);
        uint32_t s1 = (seed >> 3) % 33, s2 = (seed >> 11) % (33 - s1), left = 32 - s1 - s2, k = (63 * left) << 21 | (31 * left) << 11 | 31 * left;
        int x = seed >> 20 & 7, y = seed >> 23 & 7, z = seed >> 26 & 7, n = 1 + (seed >> 12) % 70;
        bool two = t & 1;
        mix_run(o1 + x, two ? a + y : o1 + x, s1, two || t & 2 ? b + z : 0, s2, k, n);
        mix_plain(o2 + x, two ? a + y : o2 + x, s1, two || t & 2 ? b + z : 0, s2, k, n);
        bad += memcmp(o1, o2, sizeof o1) != 0;
    }
    return bad;
}

static bool tapped(void) // true once per press
{
    static bool was;
    static int64_t last;
    int64_t now = esp_timer_get_time();
    if (now - last < 30000) return false;
    last = now;
    bool is = touch_pressed(), hit = is && !was;
    was = is;
    return hit;
}
static void playback(int mhz) // loops every gesture at up to 60 fps until tapped
{
    ESP_ERROR_CHECK(panel_set_clock(mhz));
    message(mhz == 80 ? "Playing at 80 MHz" : "Playing at 40 MHz", mhz == 80 ? "Look for specks or torn lines" : "This should look clean");
    vTaskDelay(pdMS_TO_TICKS(1800));
    for (;;) for (int g = 0; g < trace.ngest; g++) {
        const uint8_t *p; int n;
        trace_gesture(&trace, g, &p, &n);
        for (int i = 0; i < n; i++) {
            int64_t t0 = esp_timer_get_time();
            p = load_frame(p);
            show(2);
            if (tapped()) return;
            int left = (int)(FRAME_US - (esp_timer_get_time() - t0));
            if (left > 1000) vTaskDelay(pdMS_TO_TICKS(left / 1000));
        }
        for (int i = 0; i < 12; i++) { vTaskDelay(pdMS_TO_TICKS(40)); if (tapped()) return; }
    }
}

void app_main(void)
{
    bool v1 = false, has_touch = false;
    esp_err_t err = board_init(&v1, &has_touch);
    while (err != ESP_OK) { // without this chip the display stays in reset, so say so over USB
        ESP_LOGE(TAG, "Reset controller not answering: %s", esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
    if (v1) {
        for (;;) { ESP_LOGE(TAG, "This is a V1 board. This benchmark only drives the V2 display."); vTaskDelay(pdMS_TO_TICKS(3000)); }
    }
    if (!has_touch) ESP_LOGW(TAG, "Touch chip not answering. Use the BOOT button to change pages.");

    size_t size = trace_end - trace_start;
    uint8_t *data = heap_caps_aligned_alloc(64, size, MALLOC_CAP_SPIRAM);
    ui = heap_caps_aligned_alloc(64, SCR_W * SCR_H * 2, MALLOC_CAP_SPIRAM);
    for (int i = 0; i < NBUF; i++) buf[i] = heap_caps_aligned_alloc(64, STRIP_PX * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    lens_buf = heap_caps_aligned_alloc(64, LENS_PX * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    bool ok = data && ui && lens_buf;
    for (int i = 0; i < NBUF; i++) ok = ok && buf[i];
    if (!ok) {
        for (;;) { ESP_LOGE(TAG, "Out of memory"); vTaskDelay(pdMS_TO_TICKS(3000)); }
    }
    memset(lens_buf, 0x5A, LENS_PX * 2);
    memcpy(data, trace_start, size);
    glass_init();
    configASSERT(trace_open(&trace, data, assets, 700) && trace.ngest <= MAXG);
    scene.wall = trace_wall(&trace, 0);
    scene.blur = trace_wall(&trace, 1);
    scene.assets = assets;
    configASSERT(prepare_all());

    for (int i = 0; i < NBUF; i++) drawn[i] = xSemaphoreCreateBinary();
    for (int i = 0; i < 2; i++) { go[i] = xSemaphoreCreateBinary(); lens_done[i] = xSemaphoreCreateBinary(); }
    done = xSemaphoreCreateCounting(2, 0);
    // The sender (this task) shares core 0 with the second worker and must win over it.
    vTaskPrioritySet(NULL, 10);
    xTaskCreatePinnedToCore(worker, "draw1", 6144, (void *)0, 5, NULL, 1);
    xTaskCreatePinnedToCore(worker, "draw0", 6144, (void *)1, 5, NULL, 0);
    ESP_ERROR_CHECK(panel_init(40));

    message("Glass benchmark 4", "Measuring, about 20 seconds");
    vTaskDelay(pdMS_TO_TICKS(1500));
    ESP_LOGI(TAG, "free internal RAM %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    int bad = vector_check();
    printf("VECTOR,%d of 3000 differ\n", bad);
    if (bad) { message("Vector check failed", "Please send me this screen"); vTaskDelay(pdMS_TO_TICKS(4000)); }
    measure_pixels();
    for (int m = 0; m < MODES; m++) {
        if (m == 0 || MODE[m].mhz != MODE[m - 1].mhz) {
            ESP_ERROR_CHECK(panel_set_clock(MODE[m].mhz));
            page_clear();
            page_show();
            full_ms[MODE[m].mhz == 80] = panel_end() / 1e3f;
        }
        for (int g = 0; g < trace.ngest; g++) measure_gesture(g, m);
    }
    for (;;) {
        ESP_ERROR_CHECK(panel_set_clock(40));
        for (int page = 0; page < 4; page++) {
            if (page < 2) table(page == 1); else if (page == 2) table_parts(); else table_pixels();
            print_all();
            for (int i = 0; !tapped(); i++) {
                vTaskDelay(pdMS_TO_TICKS(40));
                if (i % 250 == 249) print_all(); // so a monitor opened later still catches them
            }
        }
        playback(40);
        playback(80);
    }
}
