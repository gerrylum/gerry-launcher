#include "card.h"
#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_attr.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sdcard.h"
#include "soc/soc.h"

#define FOLDER SD_PATH "/apps"
#define CODE_SHIFT (SOC_IROM_LOW - SOC_DROM_LOW) // the same slow memory as seen by the processor when it runs code
#define CHUNK 4096
enum { DO_LOAD, DO_FORGET, DO_LOOK };
typedef struct { int what, i; } order_t;
static const char *TAG = "card";
static QueueHandle_t orders;
static SemaphoreHandle_t lock;
EXT_RAM_BSS_ATTR static shelf_t next, now;          // next waits until the screens take it. now is what they show
typedef struct { uint8_t *of[MAX_SHELF]; } icons_t;
static icons_t next_icons, now_icons, old_icons;
static void free_icons(icons_t *p) { for (int i = 0; i < MAX_SHELF; i++) heap_caps_free(p->of[i]); memset(p, 0, sizeof *p); }
static bool fresh;
static volatile int free_mb = -1;
static struct { bool fresh; int i; app_main_t start; const char *why; } answer;
static uint8_t *image, *fast;      // the app in memory
static int ahead = -1;             // it was loaded before anyone asked for it, and nothing of it has run yet
static app_main_t ahead_start;
static void *given[32];            // what card_alloc handed out
static int ngiven;

static void give(int what, int i) { const order_t o = { what, i }; xQueueSend(orders, &o, portMAX_DELAY); }

void *card_alloc(size_t n)
{
    void *p = ngiven < 32 ? heap_caps_aligned_calloc(64, 1, n, MALLOC_CAP_SPIRAM) : 0;
    if (p) given[ngiven++] = p;
    return p;
}
static void forget(void)
{
    while (ngiven) heap_caps_free(given[--ngiven]);
    heap_caps_free(image); heap_caps_free(fast);
    image = fast = 0;
    ahead = -1;
}

/* ---------- reading ---------- */
static bool take(int f, void *to, size_t n, uint32_t *crc) // in pieces through internal memory, which the card reader needs
{
    static size_t size;
    uint8_t *piece = 0, *out = to;
    for (size = CHUNK; size >= 1024 && !(piece = heap_caps_malloc(size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)); size /= 2) {}
    if (!piece) return false;
    while (n) {
        size_t k = n < size ? n : size;
        off_t at = lseek(f, 0, SEEK_CUR);
        if (at % 512 && k > 512 - at % 512) k = 512 - at % 512; // whole sectors go straight into the buffer
        if (read(f, piece, k) != (ssize_t)k) break;
        memcpy(out, piece, k);
        if (crc) *crc = crc_more(*crc, piece, k);
        out += k; n -= k;
    }
    heap_caps_free(piece);
    return n == 0;
}
static const char *load(const shelf_app_t *a, app_main_t *start, bool *again) // again: another try may help
{
    char path[80];
    struct stat st;
    package_t h;
    snprintf(path, sizeof path, FOLDER "/%s", a->file);
    int f = open(path, O_RDONLY);
    *again = false;
    if (f < 0) return "Is the memory card in?";
    const char *why = "The card can\2t be read.";
    uint32_t *addr = 0, crc = 0;
    int64_t t0 = esp_timer_get_time();
    *again = true;
    if (fstat(f, &st) || !take(f, &h, sizeof h, 0)) goto end;
    if (package_check(&h, st.st_size) || h.header_crc != a->stamp) { why = "The file has changed."; *again = false; goto end; }
    image = heap_caps_aligned_alloc(64, h.image + h.zero + 64, MALLOC_CAP_SPIRAM);
    addr = heap_caps_malloc(h.naddr * 4 + 4, MALLOC_CAP_SPIRAM);
    fast = heap_caps_aligned_alloc(16, h.fast + h.fast_zero + 16, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!fast) { ESP_LOGW(TAG, "%s runs without fast memory", a->name); fast = heap_caps_aligned_alloc(16, h.fast + h.fast_zero + 16, MALLOC_CAP_SPIRAM); }
    if (!image || !addr || !fast) { why = "There isn\2t enough memory."; *again = false; goto end; }
    if (lseek(f, sizeof h + h.icon_size, SEEK_SET) < 0 || !take(f, image, h.image, &crc) || (h.fast && !take(f, fast, h.fast, &crc)) || (h.naddr && !take(f, addr, h.naddr * 4, &crc))) goto end;
    if (crc != h.crc || !package_link(&h, image, fast, addr, CODE_SHIFT)) { why = "The file is damaged."; goto end; }
    memset(image + h.image, 0, h.zero);
    memset(fast + h.fast, 0, h.fast_zero);
    // the program must be in the memory itself, not in the data cache, and nothing old may be left in the instruction cache
    if (esp_cache_msync(image, (h.image + 63) & ~63u, ESP_CACHE_MSYNC_FLAG_DIR_C2M) || esp_cache_msync(image + CODE_SHIFT, (h.image + 63) & ~63u, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST)) { why = "It can\2t be started."; *again = false; goto end; }
    *start = (app_main_t)((uint32_t)image + CODE_SHIFT + h.entry);
    ESP_LOGI(TAG, "%s: %u KB in %d ms", a->name, (unsigned)(h.image + h.fast) >> 10, (int)((esp_timer_get_time() - t0) / 1000));
    why = 0;
end:
    heap_caps_free(addr);
    close(f);
    if (why) { ESP_LOGW(TAG, "%s: %s", a->name, why); forget(); }
    return why;
}

/* ---------- which apps are there ---------- */
void card_measure(void)
{
    uint64_t size, left;
    free_mb = esp_vfs_fat_info(SD_PATH, &size, &left) == ESP_OK ? (int)(left / 1000000) : -1;
}
static void bad(shelf_t *s, const char *file, const char *why)
{
    ESP_LOGW(TAG, "%s: %s", file, why);
    if (s->nbad == MAX_BAD) return;
    strlcpy(s->bad[s->nbad].file, file, sizeof s->bad[0].file);
    s->bad[s->nbad++].why = why;
}
static int by_name(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static void look(void)
{
    EXT_RAM_BSS_ATTR static shelf_t s;
    memset(&s, 0, sizeof s);
    icons_t icons = { 0 };
    s.state = sd_state();
    if (s.state == CARD_READY) {
        s.size_mb = sd_size_mb();
        char *name[24];
        int n = 0;
        uint8_t *all = heap_caps_malloc(ICON_BYTES, MALLOC_CAP_SPIRAM); // the icon of one app in all its sizes
        DIR *d = opendir(FOLDER);
        for (struct dirent *e; d && n < 24 && (e = readdir(d));) {
            const char *dot = strrchr(e->d_name, '.');
            if (e->d_name[0] == '.' || !dot || strcasecmp(dot, ".app") || e->d_type == DT_DIR) continue; // also skips the ._ files a Mac leaves
            if (strlen(e->d_name) >= sizeof s.app[0].file) { bad(&s, e->d_name, "the file name is too long"); continue; }
            if ((name[n] = strdup(e->d_name))) n++;
        }
        if (d) closedir(d);
        qsort(name, n, sizeof *name, by_name); // so the order stays the same
        for (int i = 0; i < n; i++) {
            char path[80];
            struct stat st;
            package_t h;
            snprintf(path, sizeof path, FOLDER "/%s", name[i]);
            int f = open(path, O_RDONLY);
            const char *why = "can\2t be read";
            if (f >= 0 && !fstat(f, &st)) {
                if (st.st_size < (off_t)sizeof h) why = "not an app";
                else if (take(f, &h, sizeof h, 0) && !(why = package_check(&h, st.st_size))) {
                    for (int k = 0; k < s.n; k++) if (!strcmp(s.app[k].id, h.id)) why = "is there twice";
                    if (!why && s.n == MAX_SHELF) s.more++;
                    else if (!why) {
                        uint32_t crc = 0;
                        uint8_t *p = heap_caps_malloc(ICON_KEPT, MALLOC_CAP_SPIRAM);
                        if (!p || !all) why = "not enough memory";
                        else if (!take(f, all, ICON_BYTES, &crc) || crc != h.icon_crc) why = "damaged, copy it again";
                        else {
                            icon_pick(p, all);
                            icons.of[s.n] = p;
                            shelf_app_t *a = &s.app[s.n++];
                            strcpy(a->id, h.id); strcpy(a->name, h.name); strcpy(a->file, name[i]);
                            memcpy(a->tint, h.tint, 4);
                            a->plain = h.flags & APP_PLAIN; a->version = h.version; a->size = st.st_size; a->stamp = h.header_crc; a->icon = p;
                        }
                        if (why) heap_caps_free(p);
                    }
                }
            }
            if (f >= 0) close(f);
            if (why) bad(&s, name[i], why);
            free(name[i]);
        }
        heap_caps_free(all);
        ESP_LOGI(TAG, "%d MB, %d apps", s.size_mb, s.n);
    } else ESP_LOGI(TAG, "%s", s.state == CARD_NONE ? "no card" : "card not readable");
    xSemaphoreTake(lock, portMAX_DELAY);
    if (fresh) free_icons(&next_icons); // nobody took the last ones
    next = s; next_icons = icons;
    fresh = true;
    xSemaphoreGive(lock);
    if (s.state == CARD_READY) card_measure(); else free_mb = -1; // may take a second, so it comes last
}
int card_free_mb(void) { return free_mb; }
bool card_read(shelf_t *out)
{
    if (!lock || !fresh) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    now = *out = next;
    old_icons = now_icons;
    now_icons = next_icons; next_icons = (icons_t){ 0 };
    fresh = false;
    answer.fresh = false;
    xSemaphoreGive(lock);
    return true;
}
void card_taken(void)
{
    free_icons(&old_icons);
    give(DO_FORGET, 0);
}
void card_load(int i) { if (orders) give(DO_LOAD, i); }
void card_look(void) { if (orders) give(DO_LOOK, 0); }
bool card_loaded(int *i, app_main_t *start, const char **why)
{
    if (!lock || !answer.fresh) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    *i = answer.i; *start = answer.start; *why = answer.why;
    answer.fresh = false;
    xSemaphoreGive(lock);
    return true;
}

static void task(void *arg)
{
    static shelf_app_t a;
    sd_check();
    look();
    for (;;) {
        order_t o;
        if (!xQueueReceive(orders, &o, pdMS_TO_TICKS(3000))) { if (sd_check()) look(); continue; } // put in or taken out
        if (o.what == DO_LOOK) { sd_forget(); sd_check(); look(); continue; }
        int i = o.what == DO_FORGET ? 0 : o.i; // the first app is loaded ahead, which makes it open sooner. It only runs once it is opened
        app_main_t start = 0;
        const char *why = 0;
        if (o.what == DO_LOAD && ahead == i) start = ahead_start;
        else {
            forget();
            xSemaphoreTake(lock, portMAX_DELAY);
            bool there = i < now.n;
            if (there) a = now.app[i];
            xSemaphoreGive(lock);
            bool again = false;
            why = there ? load(&a, &start, &again) : "It is no longer there.";
            if (why && again) { sd_slower(); why = load(&a, &start, &again); } // once more, at a lower speed
        }
        ahead = -1;
        if (o.what == DO_FORGET) { if (start) { ahead = i; ahead_start = start; } continue; }
        xSemaphoreTake(lock, portMAX_DELAY);
        answer.i = i; answer.start = start; answer.why = why;
        answer.fresh = true;
        xSemaphoreGive(lock);
    }
}
void card_start(void)
{
    sd_start();
    lock = xSemaphoreCreateMutex();
    orders = xQueueCreate(8, sizeof(order_t));
    xTaskCreatePinnedToCore(task, "card", 4096, NULL, 3, NULL, 1);
}
