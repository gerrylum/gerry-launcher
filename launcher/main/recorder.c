// The recorder's task: microphone to memory card, memory card to speaker. It goes on whatever the screens do.
#include "tape.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "card.h"
#include "clear.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdcard.h"
#include "speaker.h"

#define FOLDER SD_PATH "/recordings"
#define PIECE 4096                 // bytes that go to the card at a time, 85 ms
#define LONGEST 2000000000u        // bytes, eleven and a half hours
#define SAFE_US 2000000            // so much is lost at most if the power goes
#define PATH (sizeof FOLDER + TAPE_NAME)
_Static_assert(TAPE_HZ == SOUND_HZ, "nothing is converted");
static const char *TAG = "recorder";
static const char BAD_CARD[] = "The card can\2t be written.", BAD_READ[] = "The card can\2t be read.";
static QueueHandle_t box;
static SemaphoreHandle_t lock;
EXT_RAM_BSS_ATTR static rec_t now;      // guarded by lock, as are the next lines
EXT_RAM_BSS_ATTR static tapes_t all;
static bool changed, all_changed;
#define SET(...) do { xSemaphoreTake(lock, portMAX_DELAY); __VA_ARGS__; changed = true; xSemaphoreGive(lock); } while (0)
#define SET_ALL(...) do { xSemaphoreTake(lock, portMAX_DELAY); __VA_ARGS__; all_changed = true; xSemaphoreGive(lock); } while (0)

// only used by the task
static int file = -1;
static char name[TAPE_NAME];
static uint8_t *piece;                  // in internal memory, which the card reader needs
static uint32_t bytes;                  // recorded, or still to be played
static int64_t since, safe_at;
static clear_t *clear;                  // in PSRAM, only while it records
static small_t small;
static int begun, fed, out_n, out_at;   // playing: where it began in ms; samples handed over since; what is in piece
static bool all_said;
static int turn;                        // of the last order to play. The screens learn of it together with how it went
static int seen_card = -1;

/* ---------- called from the screens ---------- */
void recorder_ask(const tape_order_t *o) { if (box) xQueueSend(box, o, 0); }
bool recorder_read(rec_t *r)
{
    if (!lock || !changed || xSemaphoreTake(lock, 0) != pdTRUE) return false;
    *r = now;
    changed = false;
    xSemaphoreGive(lock);
    return true;
}
bool recorder_list(tapes_t *t)
{
    if (!lock || !all_changed || xSemaphoreTake(lock, 0) != pdTRUE) return false;
    *t = all;
    all_changed = false;
    xSemaphoreGive(lock);
    return true;
}
void recorder_finish(void)
{
    recorder_ask(&(tape_order_t){ .what = TAPE_STOP });
    for (int i = 0; box && i < 300 && (uxQueueMessagesWaiting(box) || now.state == TAPE_STARTS || now.state == TAPE_RECORDS); i++) vTaskDelay(pdMS_TO_TICKS(10));
}

/* ---------- files ---------- */
static const char *path(const char *f) { static char p[PATH]; snprintf(p, sizeof p, FOLDER "/%s", f); return p; }
static bool get_piece(void) { if (!piece) piece = heap_caps_malloc(PIECE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL); return piece; }
static void put_away(void) // everything that is only needed while it records or plays
{
    if (file >= 0) close(file);
    file = -1;
    heap_caps_free(piece);
    piece = 0;
    heap_caps_free(clear);
    clear = 0;
    speaker_borrow(false);
    sd_let_go();
}
static void rest(const char *why)
{
    if (why) ESP_LOGW(TAG, "%s", why);
    SET(now.state = TAPE_RESTS; now.turn = turn; now.level = 0; now.why = why);
}

/* ---------- recording ---------- */
static bool store(const void *p, int n) // false if the card is full or gone, errno tells
{
    errno = 0;
    const int k = write(file, p, n);
    if (k >= 0 && k < n) errno = ENOSPC;
    return k == n;
}
static bool create(void) // a new file with the time as its name
{
    time_t t = time(0); // the clock holds local time
    if (mkdir(FOLDER, 0777) && errno != EEXIST) return false;
    for (int i = 0; i < 5; i++, t++) {
        struct tm c;
        gmtime_r(&t, &c);
        tape_name(name, c.tm_year + 1900, c.tm_mon + 1, c.tm_mday, c.tm_hour, c.tm_min, c.tm_sec);
        if ((file = open(path(name), O_CREAT | O_EXCL | O_RDWR, 0666)) >= 0) break;
        if (errno != EEXIST) return false;
    }
    if (file < 0) return false;
    tape_head(piece, 0);
    return store(piece, TAPE_HEAD) && !fsync(file);
}
static void record(void)
{
    if (!sd_keep(2000)) { rest("There is no memory card."); return; } // from now on nobody takes it away
    if (sd_state() != CARD_READY) { sd_let_go(); rest("There is no memory card."); return; }
    SET(now.state = TAPE_STARTS; now.ms = 0; now.level = 0; now.why = 0);
    bytes = 0;
    speaker_borrow(true);
    speaker_listen(true); // first, as what is said while the file is made waits in memory
    since = safe_at = esp_timer_get_time();
    if (!clear && (clear = heap_caps_malloc(clear_size(), MALLOC_CAP_SPIRAM))) clear_start(clear);
    if (!get_piece() || !clear) { put_away(); rest("There isn\2t enough memory."); return; }
    if (!create()) {
        const bool full = errno == ENOSPC, made = file >= 0;
        put_away();
        if (made) unlink(path(name));
        rest(full ? "The card is full." : BAD_CARD);
    }
}
static void done(const char *why) // keeps what there is
{
    speaker_listen(false);
    bool ok = !why;
    enum { REST = 2 * CLEAR_STEP };
    for (int late = CLEAR_LATE; ok && late > 0;) { // what is still in memory, then silence, which pushes out the last words
        if (!speaker_heard((int16_t *)piece, REST)) { memset(piece, 0, REST * 2); late -= REST; }
        clear_voice(clear, (int16_t *)piece, REST);
        if ((ok = store(piece, REST * 2))) bytes += REST * 2;
    }
    const uint32_t lost = speaker_lost();
    speaker_borrow(false); // the assistant may be waiting for the microphone
    if (lost) ESP_LOGW(TAG, "%u samples lost, the card was too slow", (unsigned)lost);
    const bool some = bytes >= TAPE_HZ; // half a second
    if (some) {
        tape_head(piece, bytes);
        ok = lseek(file, 0, SEEK_SET) == 0 && write(file, piece, TAPE_HEAD) == TAPE_HEAD;
    }
    if (close(file)) ok = false;
    file = -1;
    if (!some) unlink(path(name));
    else SET_ALL(tape_enlist(&all, name, bytes / (TAPE_HZ / 500)));
    ESP_LOGI(TAG, "%s: %u KB, stack %u", name, (unsigned)bytes >> 10, (unsigned)uxTaskGetStackHighWaterMark(0));
    rest(why ? why : !some ? "That was too short to keep." : !ok ? BAD_CARD : lost > TAPE_HZ / 10 ? "The card was too slow. A bit is missing." : 0);
    if (ok) card_measure(); // may take a second
    put_away();
}
static void hear(void)
{
    const int64_t t = esp_timer_get_time();
    if (!speaker_heard((int16_t *)piece, PIECE / 2)) {
        if (now.state == TAPE_STARTS && t - since > 3000000) { done("The microphone didn\2t start."); return; }
        vTaskDelay(pdMS_TO_TICKS(10));
        return;
    }
    const float l = speaker_loudness();
    clear_voice(clear, (int16_t *)piece, PIECE / 2);
    if (!store(piece, PIECE)) { done(errno == ENOSPC ? "The card is full. This much is saved." : "The card can\2t be written any more."); return; }
    bytes += PIECE;
    SET(now.state = TAPE_RECORDS; now.level = l; now.beat++; now.ms = bytes / (TAPE_HZ / 500));
    if (t - safe_at > SAFE_US) { safe_at = t; fsync(file); }
    if (bytes >= LONGEST) done("It was full and has been saved.");
}

/* ---------- playing ---------- */
static void hush(void)
{
    if (now.state != TAPE_PLAYS) return;
    speaker_hush();
    put_away();
    rest(0);
}
static bool open_tape(const char *f, int how, uint32_t *from, uint32_t *n, bool *whole)
{
    struct stat st;
    file = open(path(f), how);
    if (file < 0 || fstat(file, &st)) return false;
    const int k = read(file, piece, TAPE_HEAD);
    return k > 0 && tape_check(piece, k, st.st_size, from, n, whole);
}
static void play(const tape_order_t *o)
{
    uint32_t from;
    bool whole;
    turn = o->turn;
    if (!sd_keep(2000)) { rest(BAD_READ); return; }
    if (sd_state() != CARD_READY || !get_piece() || !open_tape(o->file, O_RDONLY, &from, &bytes, &whole)) { put_away(); rest(BAD_READ); return; }
    begun = o->ms;
    uint32_t at = (uint32_t)o->ms * (TAPE_HZ / 1000) * 2;
    if (at > bytes) at = bytes;
    fed = out_n = out_at = 0;
    small = (small_t){ 0 };
    all_said = false;
    bytes -= at;
    if (lseek(file, from + at, SEEK_SET) < 0) { put_away(); rest(BAD_READ); return; }
    speaker_borrow(true);
    SET(now.state = TAPE_PLAYS; now.turn = turn; now.ms = o->ms; now.why = 0);
}
static void say(void)
{
    if (out_at < out_n) {
        const int k = speaker_say((int16_t *)piece + out_at, out_n - out_at);
        out_at += k; fed += k;
    }
    if (out_at == out_n && bytes) {
        int n = bytes < PIECE ? bytes : PIECE;
        const int off = lseek(file, 0, SEEK_CUR) % 512;
        if (off && n > 512 - off) n = 512 - off; // whole sectors go straight into the buffer
        if (read(file, piece, n) != n) { speaker_hush(); put_away(); SET(now.known = false); rest(BAD_READ); return; }
        bytes -= n;
        out_n = n / 2; out_at = 0;
        clear_play(&small, (int16_t *)piece, out_n);
        return;
    }
    const int ms = begun + (fed - speaker_waiting()) / (TAPE_HZ / 1000);
    if (ms / 50 != now.ms / 50) SET(now.ms = ms);
    if (out_at == out_n && !all_said) { all_said = true; speaker_said(); }
    if (all_said && !speaker_saying()) { put_away(); rest(0); return; }
    vTaskDelay(pdMS_TO_TICKS(20)); // there is plenty to play
}

/* ---------- what is on the card ---------- */
static void look(void)
{
    if (!sd_keep(0)) return; // the screens ask again
    if (sd_state() == CARD_READY) {
        SET_ALL(all.n = all.more = 0);
        DIR *d = opendir(FOLDER);
        for (struct dirent *e; d && (e = readdir(d));) {
            const char *dot = strrchr(e->d_name, '.');
            if (e->d_name[0] == '.' || !dot || strcasecmp(dot, ".wav") || e->d_type == DT_DIR || strlen(e->d_name) >= TAPE_NAME) continue; // also skips the ._ files a Mac leaves
            SET_ALL(tape_enlist(&all, e->d_name, TAPE_UNMEASURED));
        }
        if (d) closedir(d);
        ESP_LOGI(TAG, "%d recordings", all.n + all.more);
        SET(now.known = true);
    }
    sd_let_go();
}
static bool measure(void) // the length of one more. False when all are known
{
    int i = 0;
    while (i < all.n && all.t[i].ms != TAPE_UNMEASURED) i++;
    if (i == all.n || !now.known || !sd_keep(0)) return false;
    uint32_t from = 0, n = 0;
    bool whole = true;
    const bool fine = sd_state() == CARD_READY && get_piece() && open_tape(all.t[i].file, O_RDONLY, &from, &n, &whole);
    if (file >= 0) close(file);
    file = -1;
    if (fine && !whole && from == TAPE_HEAD && (file = open(path(all.t[i].file), O_RDWR)) >= 0) { // the power went, or the card was pulled out, while it was recorded
        tape_head(piece, n);
        ESP_LOGW(TAG, "%s was not finished: %s", all.t[i].file, write(file, piece, TAPE_HEAD) == TAPE_HEAD ? "repaired" : "can't be repaired");
        close(file);
        file = -1;
    }
    SET_ALL(all.t[i].ms = fine ? (int)(n / (TAPE_HZ / 500)) : TAPE_FOREIGN);
    sd_let_go();
    return true;
}
static void delete(const char *f)
{
    if (!sd_keep(2000)) return;
    const bool ok = sd_state() == CARD_READY && !unlink(path(f));
    if (ok) { SET_ALL(tape_remove(&all, f)); card_measure(); }
    sd_let_go();
    if (!ok) SET(now.why = "It can\2t be deleted.");
}

static void do_(const tape_order_t *o)
{
    const bool on = now.state == TAPE_STARTS || now.state == TAPE_RECORDS;
    if (o->what == TAPE_STOP && on) done(0);
    if (o->what == TAPE_HUSH) hush();
    if (on || o->what == TAPE_STOP || o->what == TAPE_HUSH) return; // only stopping ends a recording
    if (o->what == TAPE_LOOK) { if (now.state == TAPE_RESTS) look(); return; }
    hush();
    if (o->what == TAPE_RECORD) record();
    if (o->what == TAPE_PLAY) play(o);
    if (o->what == TAPE_DELETE) delete(o->file);
}
static void task(void *arg)
{
    bool more = false;
    for (;;) {
        static tape_order_t o;
        if (xQueueReceive(box, &o, now.state == TAPE_RESTS && !more ? pdMS_TO_TICKS(300) : 0)) do_(&o);
        more = false;
        if (now.state == TAPE_STARTS || now.state == TAPE_RECORDS) hear();
        else if (now.state == TAPE_PLAYS) say();
        else {
            const int c = sd_changes();
            if (c != seen_card) { // put in or taken out
                seen_card = c;
                SET_ALL(all.n = all.more = 0);
                SET(now.known = false; now.card = sd_state() == CARD_READY; if (now.card) now.why = 0);
            }
            more = measure();
            if (!more && piece) { heap_caps_free(piece); piece = 0; }
        }
    }
}
void recorder_start(void)
{
    lock = xSemaphoreCreateMutex();
    QueueHandle_t q = xQueueCreate(6, sizeof(tape_order_t));
    if (!lock || !q) { ESP_LOGE(TAG, "no room"); return; }
    box = q;
    // The stack is in PSRAM: this task never writes to flash. Above the drawing tasks, as a gap in the sound is worse than a late frame
    if (xTaskCreatePinnedToCoreWithCaps(task, "recorder", 6144, 0, 6, 0, 1, MALLOC_CAP_SPIRAM) != pdPASS) { ESP_LOGE(TAG, "no task"); box = 0; }
}
