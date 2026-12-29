#include "net.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <sys/time.h>
#include "esp_attr.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "radio.h"
#include "updater.h"

#ifndef WEATHER_HOST
#define WEATHER_HOST "https://api.open-meteo.com"
#define TOWN_HOST "https://geocoding-api.open-meteo.com"
#endif
#ifndef RELEASES
#define RELEASES "https://github.com/gerrylum/gerry-launcher/releases" // tools/release.py names the files
#endif
#define ANSWER_MAX (32 * 1024)
#define MINUTE 60000000LL
enum { MSG_EVENT = 100, MSG_POWER };
static const char *TAG = "net";
typedef struct { int what, bits; bool keep; char a[41], b[65]; } msg_t;
static QueueHandle_t box;
static SemaphoreHandle_t lock;
EXT_RAM_BSS_ATTR static net_t now;            // guarded by lock, as are the next four
static bool changed, logins_new, clock_new;
EXT_RAM_BSS_ATTR static logins_t logins;
static town_t town;
static int offset;           // local time minus UTC, seconds
static bool synced;          // the internet has set the clock
static char *answer;
static atomic_int zone;                      // chosen by hand, 0: as the weather's town
static atomic_bool daily, halt;              // look for a new launcher; stop installing it
static int town_offset;
static bool town_offset_known;
static int version;                          // of this launcher
static void hold(void) { xSemaphoreTake(lock, portMAX_DELAY); }
static void let_go(void) { xSemaphoreGive(lock); }
#define SET(...) do { hold(); __VA_ARGS__; changed = true; let_go(); } while (0)

/* ---------- called from the screens ---------- */
bool net_read(net_t *out)
{
    bool c = false;
    if (!lock || xSemaphoreTake(lock, 0) != pdTRUE) return false; // next frame, then
    if (changed) { *out = now; changed = false; c = true; }
    let_go();
    return c;
}
void net_town(const town_t *t) { hold(); town = *t; let_go(); }
bool net_logins(logins_t *out) { hold(); bool n = logins_new; logins_new = false; if (n) *out = logins; let_go(); return n; }
bool net_clock_changed(int *o) { hold(); bool n = clock_new; clock_new = false; *o = offset; let_go(); return n; }
static void post(const msg_t *m) { if (box && xQueueSend(box, m, 0) != pdTRUE) ESP_LOGW(TAG, "busy, dropped %d", m->what); }
void net_ask(int cmd, const char *a, const char *b)
{
    if (cmd == CMD_STOP) { atomic_store(&halt, true); return; }
    msg_t m = { .what = cmd, .keep = !b };
    if (a) strlcpy(m.a, a, sizeof m.a);
    if (b) strlcpy(m.b, b, sizeof m.b);
    post(&m);
}
void net_zone(int id) { atomic_store(&zone, id); }
void net_look_daily(bool on) { atomic_store(&daily, on); }
void net_power(bool on) { if (!on) atomic_store(&halt, true); post(&(msg_t){ .what = MSG_POWER, .bits = on }); }
static void on_radio(int bits) { post(&(msg_t){ .what = MSG_EVENT, .bits = bits }); }

/* ---------- clock ---------- */
// The system clock holds local time, so the time from the internet is shifted before it is set. Replaces the one in lwIP.
void sntp_sync_time(struct timeval *tv)
{
    hold();
    struct timeval t = { tv->tv_sec + offset, tv->tv_usec };
    settimeofday(&t, 0);
    synced = clock_new = true;
    let_go();
    sntp_set_sync_status(SNTP_SYNC_STATUS_COMPLETED);
    ESP_LOGI(TAG, "clock set from the internet");
}
static void new_offset(int seconds, bool by_hand) // other time zone, or daylight saving began or ended
{
    hold();
    if (seconds != offset) {
        if (synced || by_hand) { struct timeval t; gettimeofday(&t, 0); t.tv_sec += seconds - offset; settimeofday(&t, 0); }
        offset = seconds;
        clock_new = true;
    }
    let_go();
}

/* ---------- web ---------- */
static esp_err_t open_page(esp_http_client_handle_t h, int *status, int64_t *size) // follows GitHub to where it keeps its files
{
    for (int hop = 0; hop < 5; hop++) {
        esp_err_t e = esp_http_client_open(h, 0);
        if (e != ESP_OK) return e;
        if ((*size = esp_http_client_fetch_headers(h)) < 0) return ESP_FAIL;
        *status = esp_http_client_get_status_code(h);
        if (*status < 301 || *status > 308 || *status == 304) return ESP_OK;
        int rest;
        esp_http_client_flush_response(h, &rest);
        if ((e = esp_http_client_set_redirection(h)) != ESP_OK) return e;
        esp_http_client_close(h);
    }
    return ESP_FAIL;
}
static esp_http_client_handle_t page(const char *url)
{
    // GitHub's addresses are over a kilobyte long, and have to fit in what is sent
    const esp_http_client_config_t c = { .url = url, .timeout_ms = 10000, .crt_bundle_attach = esp_crt_bundle_attach, .user_agent = "glass-launcher", .buffer_size = 2048, .buffer_size_tx = 4096 };
    return esp_http_client_init(&c);
}
static bool fetch(const char *url)
{
    esp_http_client_handle_t h = page(url);
    if (!h) return false;
    int n = -1, status = 0;
    int64_t size;
    answer[0] = 0;
    esp_err_t e = open_page(h, &status, &size);
    if (e == ESP_OK) n = esp_http_client_read_response(h, answer, ANSWER_MAX - 1);
    esp_http_client_cleanup(h);
    if (n >= 0) answer[n] = 0;
    ESP_LOGI(TAG, "%.40s: %s, status %d, %d bytes", url, esp_err_to_name(e), status, n);
    return n > 0 && status == 200;
}
static bool get_weather(void)
{
    char url[400];
    weather_t w;
    int off;
    hold();
    town_t t = town;
    let_go();
    // Two decimals are about 1 km, which is enough for weather
    snprintf(url, sizeof url, WEATHER_HOST "/v1/forecast?latitude=%.2f&longitude=%.2f&current=temperature_2m,weather_code,is_day,wind_speed_10m"
        "&hourly=temperature_2m&forecast_hours=%d&daily=temperature_2m_max,temperature_2m_min&forecast_days=1&timezone=auto", t.lat, t.lon, HOURS);
    bool ok = fetch(url) && read_weather(answer, &w, &off);
    hold();
    bool same = !strcmp(t.name, town.name) && t.lat == town.lat && t.lon == town.lon; // not changed meanwhile
    let_go();
    if (!same) return false;
    if (ok) { town_offset = off; town_offset_known = true; if (!atomic_load(&zone)) new_offset(off, false); }
    time_t s = time(0);
    struct tm tm;
    gmtime_r(&s, &tm);
    SET(now.weather_failed = !ok; if (ok) { now.weather = w; now.has_weather = true; now.weather_hour = tm.tm_hour; now.weather_min = tm.tm_min; now.age_min = 0; });
    return ok;
}
static void find_town(const char *name)
{
    char url[260], n[130];
    town_t t[MAX_TOWNS];
    url_text(n, name, sizeof n);
    // asks for more than it shows, as parks and airports are left out
    snprintf(url, sizeof url, TOWN_HOST "/v1/search?name=%s&count=%d&language=en&format=json", n, 3 * MAX_TOWNS);
    int k = fetch(url) ? read_towns(answer, t, MAX_TOWNS) : -1;
    SET(now.find = k < 0 ? FIND_FAILED : FIND_DONE; now.ntowns = k < 0 ? 0 : k; if (k > 0) memcpy(now.town, t, k * sizeof *t));
}

/* ---------- a new launcher ---------- */
static void up_failed(const char *why) { ESP_LOGW(TAG, "update: %s", why); SET(now.update.state = UP_FAILED; now.update.why = why); }
static bool look(void)
{
    release_t r;
    SET(now.update.state = UP_LOOKING);
    if (!fetch(RELEASES "/latest/download/launcher.txt")) { up_failed("GitHub didn\2t answer."); return false; }
    if (!read_release(answer, &r)) { up_failed("The answer makes no sense."); return false; }
    ESP_LOGI(TAG, "newest launcher: %d, here: %d", r.version, version);
    SET(now.update.release = r; now.update.state = r.version > version ? UP_FOUND : UP_LATEST);
    return true;
}
static void show_percent(int p) { if (p != now.update.percent) SET(now.update.percent = p); }
static void install(void)
{
    const release_t r = now.update.release; // only this task changes it
    char url[160];
    if (r.version <= version) { SET(now.update.state = UP_LATEST); return; }
    atomic_store(&halt, false);
    SET(now.update.state = UP_LOADING; now.update.percent = 0);
    const char *why = updater_begin(&r, show_percent);
    size_t got = 0;
    int64_t t0 = esp_timer_get_time();
    for (int tries = 0; !why && got < r.size && tries < 4; tries++) { // after a break it continues where it was
        snprintf(url, sizeof url, RELEASES "/download/v%s/glass-launcher-%s-update.bin", r.name, r.name);
        esp_http_client_handle_t h = page(url);
        int status = 0, n;
        int64_t size = 0;
        if (!h) { why = "There isn\2t enough memory."; break; }
        if (got) { char range[32]; snprintf(range, sizeof range, "bytes=%u-", (unsigned)got); esp_http_client_set_header(h, "Range", range); }
        esp_err_t e = open_page(h, &status, &size);
        ESP_LOGI(TAG, "launcher from %u: %s, status %d, %lld bytes", (unsigned)got, esp_err_to_name(e), status, size);
        if (e == ESP_OK && status != (got ? 206 : 200)) why = "GitHub doesn\2t have the file.";
        else if (e == ESP_OK) while (!why && got < r.size) {
            if (atomic_load(&halt)) { why = "Stopped."; break; }
            int most = r.size - got < ANSWER_MAX / 2 ? r.size - got : ANSWER_MAX / 2;
            for (n = 0; n < most;) { int k = esp_http_client_read(h, answer + n, most - n); if (k <= 0) break; n += k; }
            n &= n < most ? ~15 : ~0; // whole pieces of 16 bytes, except at the end
            if (n > 0) { why = updater_write(answer, n); got += n; tries = 0; }
            show_percent(15 + (int)((uint64_t)got * 84 / r.size));
            if (n < most) break;
        }
        esp_http_client_cleanup(h);
        if (atomic_load(&halt) && !why) why = "Stopped.";
        if (!why && got < r.size) vTaskDelay(pdMS_TO_TICKS(3000));
    }
    if (!why) why = updater_finish();
    updater_stop();
    ESP_LOGI(TAG, "%u bytes in %d s, free internal at least %u", (unsigned)got, (int)((esp_timer_get_time() - t0) / 1000000), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    if (why) up_failed(why); else SET(now.update.state = UP_READY; now.update.percent = 100);
}

/* ---------- the task ---------- */
static int mark_saved(ap_t *list, int n) // and adds the saved ones that are not here, so that they can be forgotten
{
    for (int i = 0; i < n; i++) list[i].saved = logins_find(&logins, list[i].ssid) >= 0;
    for (int i = 0; i < logins.n; i++) {
        bool here = false;
        for (int k = 0; k < n; k++) here |= !strcmp(list[k].ssid, logins.login[i].ssid);
        if (here) continue;
        if (n == MAX_APS) { // in place of the weakest strange one
            int k = n - 1;
            while (k > 0 && list[k].saved) k--;
            memmove(list + k, list + k + 1, (--n - k) * sizeof *list);
        }
        ap_t a = { .saved = true, .open = !logins.login[i].password[0] };
        strcpy(a.ssid, logins.login[i].ssid);
        list[n++] = a;
    }
    return n;
}
static void task(void *arg)
{
    bool power = false, up = false, joining = false, scan_wanted = false, scanning = false, sntp = false, have = logins.n;
    int tries = 0, misses = 0, at = have ? 0 : -1, problem = NET_FAILED; // at: which saved network, -1 for one that was just chosen. tries: of that one, or rounds through all the saved ones
    int64_t look_at = 0, retry = 0, weather_at = 0, got_at = 0, scan_end = 0, join_end = 0;
    login_t use = logins.login[0]; // the network being used or tried. Only this task changes `logins`
    esp_err_t e = radio_init(on_radio);
    if (e != ESP_OK) { ESP_LOGE(TAG, "radio: %s", esp_err_to_name(e)); SET(now.state = NET_FAILED); }
    for (;;) {
        msg_t m = { .what = -1 };
        xQueueReceive(box, &m, pdMS_TO_TICKS(500));
        if (e != ESP_OK) { if (m.what == CMD_FIND) SET(now.find = FIND_FAILED); if (m.what == CMD_SCAN) SET(now.scanning = false); continue; }
        int64_t t = esp_timer_get_time();
        switch (m.what) {
        case MSG_POWER:
            if (power == m.bits) break;
            power = m.bits;
            up = joining = scanning = false;
            esp_err_t p = radio_power(power);
            if (p != ESP_OK) ESP_LOGE(TAG, "radio power: %s", esp_err_to_name(p));
            retry = t; tries = 0;
            if (logins.n) { at = 0; use = logins.login[0]; have = true; }
            if (!power) scan_wanted = false;
            SET(now.state = !power ? NET_OFF : have ? NET_JOINING : NET_IDLE; now.scanning = scan_wanted; strcpy(now.ssid, use.ssid));
            break;
        case CMD_SCAN: scan_wanted = true; break;
        case CMD_JOIN:
            if (m.keep && logins_find(&logins, m.a) >= 0) use = logins.login[logins_find(&logins, m.a)];
            else if (!m.keep || strcmp(use.ssid, m.a)) { memset(&use, 0, sizeof use); strlcpy(use.ssid, m.a, sizeof use.ssid); strlcpy(use.password, m.b, sizeof use.password); }
            at = -1;
            have = true; up = joining = false; tries = 0; retry = t;
            if (power) radio_leave();
            SET(now.state = power ? NET_JOINING : NET_OFF; strcpy(now.ssid, use.ssid));
            break;
        case CMD_FORGET:
            SET(logins_remove(&logins, m.a); logins_new = true);
            if (!strcmp(use.ssid, m.a)) { // goes on with the others
                if (power) radio_leave();
                up = joining = false;
                have = logins.n; at = have ? 0 : -1; use = logins.login[0]; // zeros without any
                tries = 0; retry = t + 1000000;
                SET(now.state = !power ? NET_OFF : have ? NET_JOINING : NET_IDLE; strcpy(now.ssid, use.ssid));
            } else if (at >= 0) at = MAX(0, logins_find(&logins, use.ssid));
            break;
        case CMD_FIND: SET(now.find = up ? FIND_BUSY : FIND_FAILED; now.ntowns = 0); if (up) find_town(m.a); break;
        case CMD_LOOK: if (up) { look(); look_at = esp_timer_get_time() + 24 * 60 * MINUTE; } else up_failed("No Wi-Fi connection."); break;
        case CMD_UPDATE: if (up) install(); else up_failed("No Wi-Fi connection."); break;
        case CMD_WEATHER: got_at = 0; weather_at = t; misses = 0; SET(now.has_weather = now.weather_failed = false); break;
        case MSG_EVENT:
            if (m.bits == RADIO_SCANNED && scanning) {
                EXT_RAM_BSS_ATTR static ap_t list[MAX_APS];
                int n = mark_saved(list, radio_networks(list, MAX_APS));
                scanning = false;
                SET(memcpy(now.ap, list, sizeof list); now.naps = n; now.scanning = false);
            }
            if (m.bits == RADIO_UP && have && power && !up) {
                up = true; joining = false; tries = 0;
                SET(now.state = NET_ON; strcpy(now.ssid, use.ssid); logins_new |= logins_first(&logins, &use));
                at = 0;
                if (!sntp) { const esp_sntp_config_t s = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org"); sntp = esp_netif_sntp_init(&s) == ESP_OK; }
                else esp_sntp_restart();
                if (weather_at < t || misses) weather_at = t;
                misses = 0;
            }
            if (m.bits == RADIO_DOWN && have && power && (up || joining)) {
                const int why = radio_problem();
                static const uint8_t WAIT[] = { 1, 2, 5, 15, 30, 60 };
                const bool was = up;
                up = joining = false;
                if (was) { retry = t + 1000000; SET(now.state = NET_JOINING); break; } // the same one again first
                if (at < 0) { // Just chosen: three tries, as the first often fails for no reason. Then there is time to read why, and it is back to the saved ones
                    if (++tries < 3) { retry = t + 1000000; SET(now.state = NET_JOINING); break; }
                    SET(now.state = why);
                    tries = 0; retry = INT64_MAX;
                    if (logins.n) { at = 0; use = logins.login[0]; retry = t + 20 * 1000000LL; }
                    break;
                }
                // The saved ones are tried for good, one after the other, with growing pauses between the rounds
                if (!at) problem = why;
                at = (at + 1) % logins.n;
                use = logins.login[at];
                if (!at) tries++;
                retry = t + (at ? 300000 : WAIT[tries < 6 ? tries - 1 : 5] * 1000000LL);
                const bool lost = tries >= (logins.n > 1 ? 1 : 3); // keeps trying, but says so
                SET(now.state = lost ? problem : NET_JOINING; strcpy(now.ssid, lost ? logins.login[0].ssid : use.ssid));
            }
            break;
        }
        t = esp_timer_get_time();
        int z = atomic_load(&zone);
        if (z) new_offset(zone_offset(z, time(0) - offset), true); else if (town_offset_known) new_offset(town_offset, false);
        if (!power) continue;
        if (scan_wanted && !scanning && !joining) {
            scan_wanted = false;
            scanning = radio_scan() == ESP_OK;
            scan_end = t + 15 * 1000000LL;
            SET(now.scanning = scanning);
        }
        if (scanning && t > scan_end) { scanning = false; SET(now.scanning = false); }
        if (have && !up && !joining && !scanning && t >= retry) {
            joining = radio_join(use.ssid, use.password) == ESP_OK;
            if (at == 0 && !tries && strcmp(now.ssid, use.ssid)) SET(now.state = NET_JOINING; strcpy(now.ssid, use.ssid)); // after a chosen one that failed
            join_end = t + 25 * 1000000LL;
            retry = t + 10 * 1000000LL; // if it could not even start
        }
        if (joining && t > join_end) { radio_leave(); post(&(msg_t){ .what = MSG_EVENT, .bits = RADIO_DOWN }); join_end = INT64_MAX; } // joined, but never got an address
        hold();
        bool town_set = town.name[0];
        let_go();
        if (up && town_set && t >= weather_at) {
            bool ok = get_weather();
            t = esp_timer_get_time();
            if (ok) { misses = 0; got_at = t; weather_at = t + 20 * MINUTE; }
            else { static const uint8_t WAIT[] = { 10, 30, 60, 120 }; weather_at = t + WAIT[misses < 4 ? misses : 3] * 1000000LL; misses++; }
            ESP_LOGI(TAG, "free: %u KB internal, at least %u, largest %u, stack left %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10,
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) >> 10, (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >> 10, (unsigned)uxTaskGetStackHighWaterMark(0));
        }
        if (up && atomic_load(&daily) && t >= look_at && t > MINUTE && now.update.state != UP_READY) { // quietly: only news is worth telling
            update_t was = now.update;
            if (look()) look_at = t + 24 * 60 * MINUTE;
            else { look_at = t + 60 * MINUTE; SET(now.update = was); }
        }
        int age = got_at ? (int)((t - got_at) / MINUTE) : 0;
        if (age != now.age_min) SET(now.age_min = age);
    }
}
void net_start(const logins_t *known, const town_t *place, int utc_offset)
{
    logins = *known; town = *place; offset = utc_offset;
    strcpy(now.ssid, logins.login[0].ssid);
    version = atoi(esp_app_get_description()->version);
    int bad = updater_failed_version();
    if (bad > version) { now.update.state = UP_FAILED; now.update.why = "The last one didn\2t start here."; }
    lock = xSemaphoreCreateMutex();
    box = xQueueCreate(12, sizeof(msg_t));
    answer = heap_caps_malloc(ANSWER_MAX, MALLOC_CAP_SPIRAM);
    if (!lock || !box || !answer) { ESP_LOGE(TAG, "out of memory"); box = 0; return; }
    changed = true;
    // Below the drawing tasks, so frames come first. The stack is in PSRAM: this task never writes to flash.
    if (xTaskCreatePinnedToCoreWithCaps(task, "net", 10240, 0, 2, 0, 1, MALLOC_CAP_SPIRAM) != pdPASS) ESP_LOGE(TAG, "no task");
}
