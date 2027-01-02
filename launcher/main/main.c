// Glass launcher for the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2.
// ui.c decides what changed, two cores draw it in strips, and DMA sends the strips to the display.
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "board.h"
#include "card.h"
#include "speaker.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "net.h"
#include "nvs_flash.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "updater.h"
#include "panel.h"
#include "ui.h"

extern const uint8_t assets_start[] asm("_binary_assets_bin_start"), keys_start[] asm("_binary_keys_bin_start");
#define LENS_PX 28000
#define MAX_STRIPS 192
#define MAX_CUTS 96
#define LENS_BANDS 10
#define FRAME_US 16667
static const char *TAG = "launcher";
static uint16_t *buf[NBUF], *lens_buf;

/* ---------- drawing on two cores ---------- */
static struct { const frame_t *f; strip_t strip[MAX_STRIPS]; int n, lens_strips; atomic_int next, band, turn[NBUF]; } job; // turn: the strip that may use a buffer next
static SemaphoreHandle_t go[2], done, lens_done[2], drawn[NBUF];

static void worker(void *arg)
{
    const int me = (int)arg;
    static tint_t tint[2];
    for (;;) {
        xSemaphoreTake(go[me], portMAX_DELAY);
        const frame_t *f = job.f;
        if (f->lens) { // draw what lies under the lens first, split between the cores
            rect_t b = lens_box(f->lens);
            int w = b.x1 - b.x0, h = b.y1 - b.y0;
            for (int k; (k = atomic_fetch_add(&job.band, 1)) < LENS_BANDS;) {
                int y0 = h * k / LENS_BANDS, y1 = h * (k + 1) / LENS_BANDS;
                strip_t s = { lens_buf + y0 * w, w, { b.x0, b.y0 + y0, b.x1, b.y0 + y1 } };
                if (y1 > y0) compose(ui_scene(), f, &s, &tint[me]);
            }
            xSemaphoreGive(lens_done[me]);
            xSemaphoreTake(lens_done[!me], portMAX_DELAY);
        }
        for (int i; (i = atomic_fetch_add(&job.next, 1)) < job.n;) { // whichever core is free takes the next strip
            int slot = i % NBUF;
            for (;;) {
                panel_wait_free(slot);
                if (atomic_load(&job.turn[slot]) == i) break;
                panel_give_back(slot); // the other core claimed an earlier strip for this buffer but was interrupted: let it go first
                taskYIELD();
            }
            atomic_store(&job.turn[slot], i + NBUF);
            strip_t *s = &job.strip[i];
            s->px = buf[slot];
            if (i < job.lens_strips) draw_lens(f, lens_buf, s); else compose(ui_scene(), f, s, &tint[me]);
            swap_bytes(s->px, s->stride * (s->r.y1 - s->r.y0));
            xSemaphoreGive(drawn[slot]);
        }
        xSemaphoreGive(done);
    }
}

static void show(const frame_t *f)
{
    static rect_t cuts[MAX_CUTS];
    const rect_t *rects = f->rects;
    int n = f->nrects;
    if (f->lens) { n = cut_lens(f, cuts, MAX_CUTS); rects = cuts; } // so nothing under the lens is drawn twice
    job.f = f;
    job.n = job.lens_strips = 0;
    atomic_store(&job.next, 0);
    atomic_store(&job.band, 0);
    for (int i = 0; i < NBUF; i++) atomic_store(&job.turn[i], i);
    for (int i = 0; i < n; i++) {
        rect_t r = rects[i];
        int w = r.x1 - r.x0, h = (STRIP_PX / w) & ~1;
        for (int y = r.y0; y < r.y1; y += h) {
            configASSERT(job.n < MAX_STRIPS);
            job.strip[job.n++] = (strip_t){ 0, w, { r.x0, y, r.x1, y + h < r.y1 ? y + h : r.y1 } };
        }
        if (f->lens && i == 0) job.lens_strips = job.n;
    }
    panel_begin();
    for (int i = 0; i < 2; i++) xSemaphoreGive(go[i]);
    for (int i = 0; i < job.n; i++) {
        xSemaphoreTake(drawn[i % NBUF], portMAX_DELAY);
        panel_send(i % NBUF, &job.strip[i].r, job.strip[i].px);
    }
    for (int i = 0; i < 2; i++) xSemaphoreTake(done, portMAX_DELAY);
    panel_end();
}

/* ---------- touch and sensors ---------- */
typedef enum { E_DOWN, E_MOVE, E_UP, E_BUTTON, E_BUTTON_LONG } kind_t;
typedef struct { kind_t kind; int x, y; int64_t t; } event_t;
static QueueHandle_t events;
static volatile float gravity[3];
static volatile bool has_motion, on_usb = true, want_jolts;
static volatile bool dark, raised; // the screen is off; the board was picked up since then
static float jolt[3]; // how the board was pushed since the last frame, in g times seconds, gravity left out
static portMUX_TYPE jolt_lock = portMUX_INITIALIZER_UNLOCKED;

static void clock_to_env(void)
{
    static time_t shown = -1;
    time_t now = time(0);
    env.sec = now % 60;
    if (now / 60 == shown) return;
    shown = now / 60;
    struct tm t;
    gmtime_r(&now, &t); // the clock holds local time
    env.year = t.tm_year + 1900; env.month = t.tm_mon + 1; env.day = t.tm_mday; env.hour = t.tm_hour; env.min = t.tm_min;
}
static void set_system_time(struct tm *t) { settimeofday(&(struct timeval){ .tv_sec = mktime(t) }, 0); }
static void clock_changed(void) // the time was set on screen
{
    struct tm t = { .tm_year = env.year - 1900, .tm_mon = env.month - 1, .tm_mday = env.day, .tm_hour = env.hour, .tm_min = env.min };
    set_system_time(&t);
    board_set_time(&t);
}
static void clock_start(void)
{
    struct tm t;
    time_t built = BUILD_TIME;
    if (board_get_time(&t)) {
        time_t chip = mktime(&t);
        if (chip >= built && chip < built + 10LL * 365 * 86400) { set_system_time(&t); return; }
    }
    gmtime_r(&built, &t); // never set, or set by other firmware: start from when this was built
    set_system_time(&t);
    board_set_time(&t);
}

static void send(kind_t k, int x, int y) { event_t e = { k, x, y, esp_timer_get_time() }; xQueueSend(events, &e, k == E_MOVE ? 0 : pdMS_TO_TICKS(50)); }
static void look_for_raise(bool touched) // from lying or hanging to where one can read it
{
    static float rest[3], up = 1;
    static bool was;
    static int steady;
    const float x = gravity[0], y = gravity[1], z = gravity[2];
    if (touched && fabsf(z) > .4f) up = z > 0 ? 1 : -1; // whoever touches the screen looks at it, which tells the direction of the sensor
    if (!dark) { was = false; return; }
    float d = hypotf(hypotf(x - rest[0], y - rest[1]), z - rest[2]);
    if (!was) { was = true; steady = 0; d = 0; for (int i = 0; i < 3; i++) rest[i] = gravity[i]; }
    if (d < .12f) { steady = 0; return; }
    bool read = y > .2f && y < .97f && fabsf(x) < .45f && z * up > .1f;
    if (++steady < 8) return; // a quarter of a second
    if (read && d > .3f) { raised = true; for (int i = 0; i < 3; i++) rest[i] = gravity[i]; }
    else if (steady > 60) { steady = 0; for (int i = 0; i < 3; i++) rest[i] = gravity[i]; } // it was put down differently
}
static void sensors(void *arg)
{
    bool down = false, button = false, button_long = false;
    int lost = 0, x = 0, y = 0, lx = 0, ly = 0;
    int64_t moved = 0, pressed = 0;
    TickType_t wake = xTaskGetTickCount();
    for (unsigned n = 0;; n++) {
        int64_t now = esp_timer_get_time();
        if (board_touch(&x, &y)) {
            x = x < 0 ? 0 : x >= SCR_W ? SCR_W - 1 : x;
            y = y < 0 ? 0 : y >= SCR_H ? SCR_H - 1 : y;
            lost = 0;
            if (!down) { down = true; send(E_DOWN, x, y); lx = x; ly = y; moved = now; }
            else if (x != lx || y != ly || now - moved > 16000) { send(E_MOVE, x, y); lx = x; ly = y; moved = now; }
        } else if (down && ++lost >= 2) { down = false; send(E_UP, 0, 0); } // two misses, as a single one can be a glitch
        bool b = board_button();
        if (b && !button) { pressed = now; button_long = false; }
        if (b && !button_long && now - pressed > 1000000) { button_long = true; send(E_BUTTON_LONG, 0, 0); }
        if (!b && button && !button_long && now - pressed > 20000) send(E_BUTTON, 0, 0);
        button = b;
        float g[3];
        if (want_jolts && n % 2 == 0 && board_accel(g)) {
            static float down[3];
            static int64_t last;
            if (now - last > 200000) memcpy(down, g, sizeof down);
            last = now;
            portENTER_CRITICAL(&jolt_lock);
            for (int i = 0; i < 3; i++) { jolt[i] += (g[i] - down[i]) * .016f; down[i] += (g[i] - down[i]) * .05f; }
            portEXIT_CRITICAL(&jolt_lock);
        } else if (n % 4 == 0 && board_accel(g)) {
            for (int i = 0; i < 3; i++) gravity[i] = has_motion ? gravity[i] + (g[i] - gravity[i]) * .3f : g[i];
            has_motion = true;
            look_for_raise(down);
        }
        if (n % 1250 == 0) {
            int p; bool c, u;
            if (board_battery(&p, &c, &u)) { env.battery = p; env.charging = c; env.usb = on_usb = u; }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(8));
    }
}
static float limit(float v) { return v < -1 ? -1 : v > 1 ? 1 : v; }
static void tilt_to_env(void)
{
    static float held[2];
    if (!has_motion) return;
    env.tilt[0] = limit(gravity[0] * 2); // 30 degrees is half of gravity
    env.tilt[1] = limit(gravity[1] * 2);
    if (ui_busy()) return; // moving the light redraws every edge, so it waits until nothing else moves
    float l[2] = { limit(gravity[0] * 1.4f), limit((gravity[1] - .55f) * 1.2f) }; // neutral when held at a reading angle
    if (fabsf(l[0] - held[0]) + fabsf(l[1] - held[1]) < .06f) return;
    for (int i = 0; i < 2; i++) env.light[i] = held[i] += (l[i] - held[i]) * .35f;
}

static void *psram(size_t n) { return heap_caps_aligned_alloc(64, n, MALLOC_CAP_SPIRAM); }
/* ---------- settings kept over a restart ---------- */
static nvs_handle_t store;
static settings_t saved;
EXT_RAM_BSS_ATTR static order_t kept_order;
static void settings_load(void)
{
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); e = nvs_flash_init(); }
    settings_t s = saved = ui_settings();
    uint8_t all[64];
    size_t n = sizeof all;
    if (e || nvs_open("glass", NVS_READWRITE, &store)) { store = 0; return; }
    if (nvs_get_blob(store, "settings", all, &n) == ESP_OK) { memcpy(&s, all, n < sizeof s ? n : sizeof s); saved = s; ui_load(&s); } // may come from an older version, which stored less, or a newer one
    n = sizeof(order_t);
    if (nvs_get_blob(store, "order", ui_order(), &n) != ESP_OK) memset(ui_order(), 0, sizeof(order_t));
    kept_order = *ui_order();
}
static char kept_server[TALK_SERVER];
static void assistant_start(void)
{
    size_t n = sizeof ui_server;
    if (!store || nvs_get_str(store, "server", ui_server, &n) != ESP_OK) ui_server[0] = 0;
    strcpy(kept_server, ui_server);
    static talk_place_t p;
    n = sizeof p;
    if (!store || nvs_get_blob(store, "place", &p, &n) != ESP_OK || n != sizeof p) memset(&p, 0, sizeof p);
    p.url[sizeof p.url - 1] = p.token[sizeof p.token - 1] = p.ssid[sizeof p.ssid - 1] = 0;
    ui_anywhere = p.url[0];
    talk_start(psram);
    talk_server(ui_server, &p);
    ui_talk = talk_ask;
}
static void assistant(void) // passes news both ways
{
    static talk_place_t p;
    talk_read(&talk);
    wish_t w;
    if (talk_wish(&w)) { char how[WISH_ANSWER]; ui_wish(&w, how, sizeof how); talk_granted(w.turn, how); }
    talk_network(net.state == NET_ON ? net.ssid : "");
    if (!ui_busy() && talk_found(&p)) {
        ui_anywhere = p.url[0];
        if (store) { if (p.url[0]) nvs_set_blob(store, "place", &p, sizeof p); else nvs_erase_key(store, "place"); nvs_commit(store); }
    }
    if (!strcmp(ui_server, kept_server) || ui_busy()) return;
    strcpy(kept_server, ui_server);
    talk_server(ui_server, 0);
    if (!store) return;
    if (ui_server[0]) nvs_set_str(store, "server", ui_server); else nvs_erase_key(store, "server");
    nvs_commit(store);
}
static void recordings(void) // passes news both ways
{
    recorder_read(&rec);
    recorder_list(&tapes);
}
static int utc_offset = UTC_OFFSET * 3600;
static void online_start(void) // the network, the town and the time zone from last time
{
    static logins_t all;
    login_t l = { 0 };
    town_t t = { 0 };
    size_t n = sizeof all;
    if (store) {
        if (nvs_get_blob(store, "logins", &all, &n) != ESP_OK || n != sizeof all || !logins_sound(&all)) memset(&all, 0, sizeof all);
        n = sizeof l; // launchers before 1.1.5 know one network, and may have chosen another one since
        if (nvs_get_blob(store, "wifi", &l, &n) == ESP_OK && n == sizeof l && l.ssid[0] && memchr(l.ssid, 0, sizeof l.ssid) && memchr(l.password, 0, sizeof l.password)) logins_first(&all, &l);
        n = sizeof t;
        if (nvs_get_blob(store, "town", &t, &n) == ESP_OK && n == sizeof t) { place = t; ui_fahrenheit = t.fahrenheit; }
        int32_t o;
        if (nvs_get_i32(store, "offset", &o) == ESP_OK) utc_offset = o;
    }
    net.state = !ui_settings().wifi ? NET_OFF : all.n ? NET_JOINING : NET_IDLE;
    net_zone(ui_settings().zone);
    net_look_daily(ui_settings().look);
    net_start(&all, &place, utc_offset);
}
static void restart(void)
{
    recorder_finish();
    if (store && memcmp(ui_order(), &kept_order, sizeof kept_order)) nvs_set_blob(store, "order", ui_order(), sizeof(order_t));
    settings_t s = ui_settings();
    if (store) { nvs_set_blob(store, "settings", &s, sizeof s); nvs_commit(store); }
    panel_brightness(0);
    esp_restart();
}
static void on_system(int what)
{
    if (what == SYS_SPEED) { env.speed = !env.speed; env.note[0] = 0; if (env.speed) strcpy(env.note, "Speed display on"); }
    if (what == SYS_RESTART) restart();
    if (what == SYS_ERASE) { // the whole area, so that nothing of the password is left
        recorder_finish();
        if (store) nvs_close(store);
        nvs_flash_deinit();
        ESP_ERROR_CHECK_WITHOUT_ABORT(nvs_flash_erase());
        panel_brightness(0);
        esp_restart();
    }
}
static void ask_net(int cmd, const char *a, const char *b)
{
    if (cmd == CMD_WEATHER) net_town(&place);
    net_ask(cmd, a, b);
}
static void online(bool resting) // passes news both ways
{
    static int power = -1;
    static town_t kept;
    static bool first = true;
    int want = ui_settings().wifi && !(resting && !on_usb); // with the screen off on battery the radio is off too
    if (want != power) { power = want; net_power(want); }
    net_zone(ui_settings().zone);
    net_look_daily(ui_settings().look);
    if (net_read(&net)) { if (!ui_settings().wifi) net.state = NET_OFF; }
    if (ui_busy()) return; // storing takes a moment, so not while something moves
    int o;
    if (net_clock_changed(&o)) {
        time_t s = time(0);
        struct tm t;
        gmtime_r(&s, &t);
        board_set_time(&t);
        if (o != utc_offset && store) { nvs_set_i32(store, "offset", o); nvs_commit(store); }
        utc_offset = o;
    }
    if (!store) return;
    static logins_t l;
    if (net_logins(&l)) { nvs_set_blob(store, "logins", &l, sizeof l); nvs_set_blob(store, "wifi", &l.login[0], sizeof l.login[0]); nvs_commit(store); } // the second for an older launcher, should this one be replaced by it
    town_t p = place;
    p.fahrenheit = ui_fahrenheit;
    if (first) { kept = p; first = false; }
    if (memcmp(&p, &kept, sizeof p)) { kept = p; nvs_set_blob(store, "town", &p, sizeof p); nvs_commit(store); }
}
static void settings_save(int64_t now) // three seconds after the last change
{
    if (store && memcmp(ui_order(), &kept_order, sizeof kept_order)) {
        static int64_t changed;
        EXT_RAM_BSS_ATTR static order_t last;
        if (memcmp(ui_order(), &last, sizeof last)) { last = *ui_order(); changed = now; }
        if (now - changed >= 3000000) { kept_order = last; if (nvs_set_blob(store, "order", &kept_order, sizeof kept_order) == ESP_OK) nvs_commit(store); }
    }
    static settings_t seen;
    static int64_t since;
    settings_t s = ui_settings();
    if (memcmp(&s, &seen, sizeof s)) { seen = s; since = now; }
    if (!store || !memcmp(&s, &saved, sizeof s) || now - since < 3000000) return;
    saved = s;
    if (nvs_set_blob(store, "settings", &s, sizeof s) == ESP_OK) nvs_commit(store);
}

/* ---------- apps on the memory card ---------- */
static void app_key(char out[16], const char *id) { snprintf(out, 16, "a.%.12s", id); }
static void forget_app(const char *id)
{
    char key[16];
    app_key(key, id);
    if (!strcmp(id, "dice")) memset(saved.old_dice, 0, sizeof saved.old_dice);
    if (store) { nvs_erase_key(store, key); nvs_commit(store); }
}
EXT_RAM_BSS_ATTR static shelf_t shelf;
static void apps(void) // passes news both ways
{
    int i;
    app_main_t start;
    const char *why;
    if (ui_card_idle() && card_read(&shelf)) { ui_shelf(&shelf); card_taken(); }
    env.card_free = card_free_mb();
    if (card_loaded(&i, &start, &why)) {
        uint8_t data[APP_SAVED];
        size_t n = sizeof data;
        char key[16];
        app_key(key, shelf.app[i].id);
        if (!store || nvs_get_blob(store, key, data, &n) != ESP_OK) {
            n = 0;
            if (!strcmp(shelf.app[i].id, "dice") && saved.old_dice[1]) memcpy(data, saved.old_dice, n = sizeof saved.old_dice); // chosen when the dice were part of the launcher
        }
        ui_app_loaded(i, start, why, data, n);
    }
    if (ui_busy() || !store) return;
    char id[16], key[16];
    uint8_t data[APP_SAVED];
    size_t n;
    if (ui_app_saved(id, data, &n)) { app_key(key, id); if (nvs_set_blob(store, key, data, n) == ESP_OK) nvs_commit(store); }
}

static void sounds(void)
{
    static int heard = -1;
    settings_t s = ui_settings();
    int v = s.bell ? s.volume : 0;
    speaker_volume(v / 100.f);
    knock_t k[16];
    int n = ui_knocks(k, 16);
    if (ui_sound_soon()) speaker_wake();
    int c = ui_chime();
    if (c) speaker_chime(c > 0);
    for (int i = 0; i < n; i++) speaker_knock(&k[i]);
    if (heard < 0) heard = v;
    if (v != heard && !ui_touched()) { heard = v; speaker_knock(&(knock_t){ .speed = 14, .pitch = 1 }); } // lets the new volume be heard
}

static int64_t bake_until;
static bool more(void) { return esp_timer_get_time() < bake_until; }
static void stop(const char *why) { for (;;) { ESP_LOGE(TAG, "%s", why); vTaskDelay(pdMS_TO_TICKS(3000)); } }

void app_main(void)
{
    board_t board;
    while (board_init(&board) != ESP_OK) { ESP_LOGE(TAG, "Reset controller not answering"); vTaskDelay(pdMS_TO_TICKS(3000)); } // the display would stay in reset
    if (board.v1) stop("This is a V1 board. This launcher only drives the V2 display.");
    ESP_LOGI(TAG, "touch %d, motion %d, clock %d, power %d", board.touch, board.motion, board.clock, board.power);
    clock_start();
    clock_to_env();

    bool ok = true;
    for (int i = 0; i < NBUF; i++) ok = (buf[i] = heap_caps_aligned_alloc(64, STRIP_PX * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)) && ok;
    lens_buf = heap_caps_aligned_alloc(64, LENS_PX * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!ok || !lens_buf || !ui_init(assets_start, keys_start, psram)) stop("Out of memory");
    ui_set_clock = clock_changed;
    ui_net = ask_net;
    ui_system = on_system;
    ui_clear = forget_app;
    const char *v = esp_app_get_description()->version; // "9 1.0.0", see CMakeLists.txt
    env.version = atoi(v);
    v = strchr(v, ' ') ? strchr(v, ' ') + 1 : v;
    strlcpy(env.name, v, sizeof env.name);
    settings_load();
    speaker_init(psram);
    online_start();
    assistant_start();
    ui_load_app = card_load;
    ui_app_alloc = card_alloc;
    ui_card_look = card_look;
    card_start();
    recorder_start();
    ui_tape = recorder_ask;
    ESP_LOGI(TAG, "free: %u KB internal, %u KB PSRAM", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >> 10);

    for (int i = 0; i < NBUF; i++) drawn[i] = xSemaphoreCreateBinary();
    for (int i = 0; i < 2; i++) { go[i] = xSemaphoreCreateBinary(); lens_done[i] = xSemaphoreCreateBinary(); }
    done = xSemaphoreCreateCounting(2, 0);
    events = xQueueCreate(32, sizeof(event_t));
    vTaskPrioritySet(NULL, 10); // this task sends the strips and must win over the drawing on its own core
    xTaskCreatePinnedToCore(worker, "draw1", 6144, (void *)0, 5, NULL, 1);
    xTaskCreatePinnedToCore(worker, "draw0", 6144, (void *)1, 5, NULL, 0);
    xTaskCreatePinnedToCore(sensors, "sensors", 4096, NULL, 11, NULL, 0);
    ESP_ERROR_CHECK(panel_init(80));

    int64_t last = esp_timer_get_time(), touched = last, busy_us = 0, ready_at = 0;
    int level = -1, frames = 0;
    uint32_t worst = 0;
    bool off = false, swallow = false, glance = false, well = false;
    for (;;) {
        int64_t start = esp_timer_get_time();
        event_t e;
        while (xQueueReceive(events, &e, off ? pdMS_TO_TICKS(500) : 0)) {
            touched = start = esp_timer_get_time();
            glance = false;
            if (off) { // the touch that wakes the screen does nothing else
                panel_power(true);
                off = dark = false;
                level = -1;
                swallow = e.kind == E_DOWN;
                last = start = esp_timer_get_time();
                ui_redraw();
                continue;
            }
            if (swallow) { swallow = e.kind != E_UP; continue; }
            double ms = e.t / 1e3;
            switch (e.kind) {
            case E_DOWN: ui_down(e.x, e.y, ms); break;
            case E_MOVE: ui_move(e.x, e.y, ms); break;
            case E_UP: ui_up(); break;
            case E_BUTTON: ui_home(); break;
            case E_BUTTON_LONG: on_system(SYS_SPEED); break;
            }
        }
        online(off);
        apps();
        assistant();
        recordings();
        if (ui_talking()) touched = start; // nobody has to touch the screen while they talk
        if (net.update.state == UP_READY) { if (!ready_at) ready_at = start; else if (start - ready_at > 2000000) restart(); } // the new launcher is in
        if (ui_ringing(start / 1e3)) { // a timer ran out: the screen comes on and stays on
            touched = start;
            glance = false;
            if (off) {
                panel_power(true);
                off = dark = false;
                level = -1;
                last = start;
                ui_redraw();
            }
        }
        if (off && raised && ui_settings().raise) { // picked up: on for a few seconds, or as usual once it is touched
            panel_power(true);
            off = dark = false; glance = true;
            level = -1;
            touched = last = start = esp_timer_get_time();
            ui_redraw();
        }
        raised = false;
        if (off) { want_jolts = false; continue; }
        if (!well && start > 15000000) { well = true; updater_all_well(); } // it has been drawing for a while
        int64_t idle = start - touched;
        int64_t until = glance ? 10 : ui_off_after(on_usb);
        if (until && idle > until * 1000000LL && !ui_busy() && net.update.state != UP_LOADING && net.update.state != UP_READY) { panel_power(false); off = dark = true; raised = false; continue; }
        clock_to_env();
        tilt_to_env();
        env.wall_s = start / 1e6;
        want_jolts = ui_wants_motion();
        if (want_jolts) { // shaking the board rolls the dice
            float j[3], dt = (start - last) / 1e6f;
            portENTER_CRITICAL(&jolt_lock);
            memcpy(j, jolt, sizeof j); memset(jolt, 0, sizeof jolt);
            portEXIT_CRITICAL(&jolt_lock);
            if (dt > .001f && ui_motion(j[0] / dt, j[1] / dt, j[2] / dt, dt)) touched = start;
        }
        const frame_t *f = ui_frame((start - last) / 1e6f, start / 1e3);
        last = start;
        sounds();
        bool drew = f->nrects > 0;
        if (drew) {
            show(f);
            uint32_t us = esp_timer_get_time() - start;
            if (ui_busy()) { frames++; busy_us += us > FRAME_US ? us : FRAME_US; if (us > worst) worst = us; }
        }
        if (!ui_busy() && frames > 10) { // sum up the motion that just ended
            float fps = 1e6f * frames / busy_us;
            ESP_LOGI(TAG, "%d frames, %.1f fps, slowest %.1f ms", frames, fps, worst / 1e3f);
            if (env.speed) snprintf(env.note, sizeof env.note, "%.0f fps, %.0f ms, %u KB", fps, worst / 1e3f, (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) >> 10); // average, slowest frame, least free memory so far
            frames = 0; busy_us = 0; worst = 0;
        }
        int want = lroundf(255 * (.06f + .94f * powf(ui_settings().brightness / 100.f, 1.5f)));
        if (ui_dim_after() && idle > ui_dim_after() * 1000000LL) want = want / 6 + 4;
        if (want != level) { // fade when dimming or waking, follow the slider at once
            if (level < 0) level = 0;
            int d = want - level, s = d / 6 ? d / 6 : d > 0 ? 1 : -1;
            level += s;
            panel_brightness(level);
        }
        bake_until = start + FRAME_US - 3500;
        if (more()) ui_prefetch(more);
        if (!ui_busy()) settings_save(start);
        int left = FRAME_US - (int)(esp_timer_get_time() - start);
        if (!drew && !ui_busy() && !ui_rolling() && want == level) { event_t peek; xQueuePeek(events, &peek, pdMS_TO_TICKS(33)); } // resting: a touch ends the wait
        else if (left > 0) vTaskDelay(pdMS_TO_TICKS((left + 500) / 1000));
        else vTaskDelay(0);
    }
}
