#include "net.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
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
#include "radio.h"

#ifndef WEATHER_HOST
#define WEATHER_HOST "https://api.open-meteo.com"
#define TOWN_HOST "https://geocoding-api.open-meteo.com"
#endif
#define ANSWER_MAX (32 * 1024)
#define MINUTE 60000000LL
enum { MSG_EVENT = 100, MSG_POWER };
static const char *TAG = "net";
typedef struct { int what, bits; bool keep; char a[41], b[65]; } msg_t;
static QueueHandle_t box;
static SemaphoreHandle_t lock;
EXT_RAM_BSS_ATTR static net_t now;            // guarded by lock, as are the next four
static bool changed, login_new, clock_new;
static login_t login;
static town_t town;
static int offset;           // local time minus UTC, seconds
static bool synced;          // the internet has set the clock
static char *answer;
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
bool net_login(login_t *out) { hold(); bool n = login_new; login_new = false; if (n) *out = login; let_go(); return n; }
bool net_clock_changed(int *o) { hold(); bool n = clock_new; clock_new = false; *o = offset; let_go(); return n; }
static void post(const msg_t *m) { if (box && xQueueSend(box, m, 0) != pdTRUE) ESP_LOGW(TAG, "busy, dropped %d", m->what); }
void net_ask(int cmd, const char *a, const char *b)
{
    msg_t m = { .what = cmd, .keep = !b };
    if (a) strlcpy(m.a, a, sizeof m.a);
    if (b) strlcpy(m.b, b, sizeof m.b);
    post(&m);
}
void net_power(bool on) { post(&(msg_t){ .what = MSG_POWER, .bits = on }); }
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
static void new_offset(int seconds) // other time zone, or daylight saving began or ended
{
    hold();
    if (seconds != offset) {
        if (synced) { struct timeval t; gettimeofday(&t, 0); t.tv_sec += seconds - offset; settimeofday(&t, 0); }
        offset = seconds;
        clock_new = true;
    }
    let_go();
}

/* ---------- web ---------- */
static bool fetch(const char *url)
{
    const esp_http_client_config_t c = { .url = url, .timeout_ms = 10000, .crt_bundle_attach = esp_crt_bundle_attach, .user_agent = "glass-launcher", .buffer_size = 1024, .buffer_size_tx = 1024 };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return false;
    int n = -1, status = 0;
    answer[0] = 0;
    esp_err_t e = esp_http_client_open(h, 0);
    if (e == ESP_OK && esp_http_client_fetch_headers(h) >= 0) {
        n = esp_http_client_read_response(h, answer, ANSWER_MAX - 1);
        status = esp_http_client_get_status_code(h);
    }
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
    if (ok) new_offset(off);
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

/* ---------- the task ---------- */
static void task(void *arg)
{
    bool power = false, up = false, joining = false, proven = login.ssid[0], scan_wanted = false, scanning = false, sntp = false, have = login.ssid[0];
    int tries = 0, misses = 0;
    int64_t retry = 0, weather_at = 0, got_at = 0, scan_end = 0, join_end = 0;
    login_t use = login; // the network being used or tried; `login` is the one that is stored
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
            if (!power) scan_wanted = false;
            SET(now.state = !power ? NET_OFF : have ? NET_JOINING : NET_IDLE; now.scanning = scan_wanted);
            break;
        case CMD_SCAN: scan_wanted = true; break;
        case CMD_JOIN:
            if (!m.keep || strcmp(use.ssid, m.a)) { memset(&use, 0, sizeof use); strlcpy(use.ssid, m.a, sizeof use.ssid); strlcpy(use.password, m.b, sizeof use.password); proven = false; }
            have = true; up = joining = false; tries = 0; retry = t;
            if (power) radio_leave();
            SET(now.state = power ? NET_JOINING : NET_OFF; strcpy(now.ssid, use.ssid));
            break;
        case CMD_FORGET:
            if (power) radio_leave();
            have = up = joining = proven = false;
            memset(&use, 0, sizeof use);
            SET(memset(&login, 0, sizeof login); login_new = true; now.state = power ? NET_IDLE : NET_OFF; now.ssid[0] = 0);
            break;
        case CMD_FIND: SET(now.find = up ? FIND_BUSY : FIND_FAILED; now.ntowns = 0); if (up) find_town(m.a); break;
        case CMD_WEATHER: got_at = 0; weather_at = t; misses = 0; SET(now.has_weather = now.weather_failed = false); break;
        case MSG_EVENT:
            if (m.bits == RADIO_SCANNED && scanning) {
                EXT_RAM_BSS_ATTR static ap_t list[MAX_APS];
                int n = radio_networks(list, MAX_APS);
                scanning = false;
                SET(memcpy(now.ap, list, sizeof list); now.naps = n; now.scanning = false);
            }
            if (m.bits == RADIO_UP && have && power && !up) {
                up = true; joining = false; tries = 0;
                SET(now.state = NET_ON; if (memcmp(&login, &use, sizeof use)) { login = use; login_new = true; });
                proven = true;
                if (!sntp) { const esp_sntp_config_t s = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org"); sntp = esp_netif_sntp_init(&s) == ESP_OK; }
                else esp_sntp_restart();
                if (weather_at < t || misses) weather_at = t;
                misses = 0;
            }
            if (m.bits == RADIO_DOWN && have && power && (up || joining)) {
                int problem = radio_problem();
                up = joining = false;
                tries++;
                // A known network is tried for good, at growing distances. A new one gets three tries, as the first often fails for no reason.
                bool stop = !proven && tries >= 3;
                static const uint8_t WAIT[] = { 1, 2, 5, 15, 30, 60 };
                retry = stop ? INT64_MAX : t + (proven ? WAIT[tries < 6 ? tries - 1 : 5] : 1) * 1000000LL;
                if (stop || (proven && tries >= 3)) SET(now.state = problem); else SET(now.state = NET_JOINING);
            }
            break;
        }
        t = esp_timer_get_time();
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
        int age = got_at ? (int)((t - got_at) / MINUTE) : 0;
        if (age != now.age_min) SET(now.age_min = age);
    }
}
void net_start(const login_t *known, const town_t *place, int utc_offset)
{
    login = *known; town = *place; offset = utc_offset;
    strcpy(now.ssid, login.ssid);
    lock = xSemaphoreCreateMutex();
    box = xQueueCreate(12, sizeof(msg_t));
    answer = heap_caps_malloc(ANSWER_MAX, MALLOC_CAP_SPIRAM);
    if (!lock || !box || !answer) { ESP_LOGE(TAG, "out of memory"); box = 0; return; }
    changed = true;
    // Below the drawing tasks, so frames come first. The stack is in PSRAM: this task never writes to flash.
    if (xTaskCreatePinnedToCoreWithCaps(task, "net", 10240, 0, 2, 0, 1, MALLOC_CAP_SPIRAM) != pdPASS) ESP_LOGE(TAG, "no task");
}
