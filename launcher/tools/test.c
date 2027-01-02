// PC test: plays script.txt through the launcher's C code, compares it with the mockup's pictures, and checks
// that redrawing only what changed gives the same picture as redrawing everything.
// cc -o test tools/test.c main/ui.c main/weather.c main/glass.c main/zones.c main/release.c main/logins.c main/package.c main/json.c main/talk_read.c main/tape.c main/clear.c -Imain -I../sdk -lm -ldl && ./test main/assets.bin tools/script.txt <shots dir>
// With an app on the card: cc -shared -fPIC -o dice.so ../apps/dice/app.c ../apps/dice/dice.c -I../sdk -I../apps/dice -Wa,-I../apps/dice -lm
// and APP=./dice.so ICON=../apps/dice/icon.bin ./test ... The app then has number 5, as APPS says.
// NAMES="Star Freight,Rooftop Rascal" puts apps with these names on the card, for names.txt.
#include "ui.h"
#include "clear.h"
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint16_t fb[SCR_W * SCR_H], full[SCR_W * SCR_H], buf[7360], lens_px[40000];
static tint_t tint;
static size_t used;
static void *grab(size_t n) { used += n; return aligned_alloc(64, (n + 63) & ~(size_t)63); }
static bool yes(void) { return true; }
static int most_rects, most_ops;
static void paint(const frame_t *f, uint16_t *out)
{
    static rect_t cuts[96];
    const rect_t *rs = f->rects;
    int n = f->nrects;
    if (!n) return;
    if (f->lens) {
        rect_t b = lens_box(f->lens);
        strip_t s = { lens_px, b.x1 - b.x0, b };
        if (s.stride * (b.y1 - b.y0) > 40000) { puts("lens too big"); exit(1); }
        compose(ui_scene(), f, &s, &tint);
        n = cut_lens(f, cuts, 96); rs = cuts;
    }
    if (n > most_rects) most_rects = n;
    if (f->nops > most_ops) most_ops = f->nops;
    for (int i = 0; i < n; i++) {
        rect_t r = rs[i];
        int w = r.x1 - r.x0, h = (7360 / w) & ~1;
        if ((r.x0 | r.y0 | r.x1 | r.y1) & 1) { puts("odd window"); exit(1); }
        for (int y = r.y0; y < r.y1; y += h) {
            strip_t s = { buf, w, { r.x0, y, r.x1, y + h < r.y1 ? y + h : r.y1 } };
            if (f->lens && !i) draw_lens(f, lens_px, &s); else compose(ui_scene(), f, &s, &tint);
            for (int q = s.r.y0; q < s.r.y1; q++) memcpy(out + q * SCR_W + r.x0, buf + (q - s.r.y0) * w, w * 2);
        }
    }
}
static double ms = 1e6;
/* the memory card, played by a shared library */
static shelf_t card;
static void *lib, *given[64];
static int ngiven, wanted = -1, delay;
static uint8_t kept[APP_SAVED];
static size_t nkept;
static void *lend(size_t n) { void *p = aligned_alloc(64, (n + 63) & ~(size_t)63); memset(p, 0, n); return given[ngiven++] = p; }
static void want(int i) { while (ngiven) free(given[--ngiven]); if (lib) dlclose(lib); lib = 0; wanted = i; delay = 5; }
static void deliver(void)
{
    char id[16]; size_t n;
    if (ui_app_saved(id, kept, &n)) nkept = n;
    if (wanted < 0 || delay-- > 0) return;
    int i = wanted;
    wanted = -1;
    lib = dlopen(getenv("APP"), RTLD_NOW | RTLD_LOCAL);
    if (!lib) puts(dlerror());
    ui_app_loaded(i, lib ? (app_main_t)dlsym(lib, "app_entry") : 0, lib ? 0 : "Is the memory card in?", kept, nkept);
}
static void card_in(void)
{
    if (!getenv("APP")) { ui_shelf(&card); return; }
    static uint8_t icon[ICON_KEPT];
    FILE *f = fopen(getenv("ICON"), "rb");
    static uint8_t all[ICON_BYTES];
    if (!f || fread(all, 1, sizeof all, f) != sizeof all) { puts("no icon"); exit(1); }
    fclose(f);
    icon_pick(icon, all);
    card = (shelf_t){ .state = CARD_READY, .n = 1, .size_mb = 31900, .nbad = 1, .app = { { "dice", "Dice", "dice.app", { 25, 16, 51, 168 }, true, 1, 700000, 1, icon } }, .bad = { { "notes.app", "damaged, copy it again" } } };
    const char *more = getenv("MORE"); // pretend there are more apps
    for (int i = 1; more && i <= atoi(more) && i < MAX_SHELF; i++) { card.app[i] = card.app[0]; snprintf(card.app[i].id, 13, "copy%d", i); snprintf(card.app[i].name, 20, "Copy %d", i); card.n = i + 1; }
    char *names = getenv("NAMES"); // or apps with these names, with commas between them
    if (names) { names = strdup(names); card.n = 0; for (char *t = strtok(names, ","); t && card.n < MAX_SHELF; t = strtok(0, ",")) { card.app[card.n] = card.app[0]; snprintf(card.app[card.n].id, 13, "n%d", card.n); snprintf(card.app[card.n++].name, 20, "%s", t); } free(names); }
    ui_load_app = want; ui_app_alloc = lend;
    ui_shelf(&card);
}
/* the recorder: what recorder.c would do, without sound */
static tapes_t on_card;
static double tape_from;
static void tape_do(const tape_order_t *o)
{
    const bool on = rec.state == TAPE_STARTS || rec.state == TAPE_RECORDS;
    if (o->what == TAPE_RECORD) { rec.state = TAPE_STARTS; rec.ms = 0; tape_from = ms; }
    if (o->what == TAPE_STOP && on) {
        char f[TAPE_NAME];
        tape_name(f, env.year, env.month, env.day, env.hour, env.min, on_card.n % 60);
        rec.state = TAPE_RESTS;
        if (rec.ms < 500) rec.why = "That was too short to keep."; else { tape_enlist(&on_card, f, rec.ms); tapes = on_card; }
    }
    if (o->what == TAPE_PLAY) { rec.turn = o->turn; rec.state = TAPE_PLAYS; tape_from = ms - o->ms; }
    if (o->what == TAPE_HUSH && rec.state == TAPE_PLAYS) rec.state = TAPE_RESTS;
    if (o->what == TAPE_DELETE) { rec.state = TAPE_RESTS; tape_remove(&on_card, o->file); tapes = on_card; }
    if (o->what == TAPE_LOOK) { rec.known = true; tapes = on_card; }
}
static void tape_goes_on(void)
{
    const int t = ms - tape_from;
    if (rec.state == TAPE_STARTS && t > 200) rec.state = TAPE_RECORDS;
    if (rec.state == TAPE_RECORDS && t / 85 != rec.ms / 85) { rec.ms = t; rec.beat++; rec.level = .02f + .2f * fabs(sin(t / 300.) * sin(t / 1100.)); }
    if (rec.state == TAPE_PLAYS) { rec.ms = t / 50 * 50; int all = 1000; for (int i = 0; i < tapes.n; i++) if (tapes.t[i].ms > 0 && i == 0) all = tapes.t[i].ms; if (t > all) rec.state = TAPE_RESTS; }
}
static void tapes_there(int n)
{
    memset(&on_card, 0, sizeof on_card);
    static const char *const F[8] = { "2026-12-28 20-41-07.wav", "2026-12-28 09-05-00.wav", "2026-12-27 18-30-12.wav", "2026-12-23 12-00-59.wav", "2026-07-04 00-10-00.wav", "2025-11-30 23-59-59.wav", "Band practice, second try, too long.WAV", "music.wav" };
    static const int L[8] = { 42300, 5400, 3723000, 61000, 754000, 1300, 90000, TAPE_FOREIGN };
    for (int i = 0; i < n; i++) { char f[TAPE_NAME]; if (i >= 8) tape_name(f, 2024, 1 + i % 12, 1 + i % 28, i % 24, i % 60, 0); tape_enlist(&on_card, i < 8 ? F[i] : f, i < 8 ? L[i] : i * 1000); }
    rec.card = true; rec.known = false; tapes = (tapes_t){ 0 };
    ui_tape = tape_do;
}
static int taping(void) // the files of the recorder
{
    static uint8_t h[TAPE_HEAD];
    static tapes_t t;
    uint32_t from, n;
    bool whole;
    int bad = 0, w[6];
    tape_head(h, 48000);
    if (!tape_check(h, sizeof h, 48512, &from, &n, &whole) || from != 512 || n != 48000 || !whole) bad++, puts("head");
    if (!tape_check(h, sizeof h, 20512, &from, &n, &whole) || n != 20000 || whole) bad++, puts("cut short");
    tape_head(h, 0);
    if (!tape_check(h, sizeof h, 9999, &from, &n, &whole) || n != 9486 || whole) bad++, puts("never finished");
    if (!tape_check(h, sizeof h, 512, &from, &n, &whole) || n) bad++, puts("nothing");
    tape_head(h, 48000); h[24] = 0x44;
    if (tape_check(h, sizeof h, 48512, &from, &n, &whole)) bad++, puts("another rate");
    for (int i = 0; i < 200000; i++) { // whatever the file holds, it only reads what it was given
        tape_head(h, rand());
        for (int k = rand() % 6; k >= 0; k--) h[rand() % 60] = rand();
        const size_t k = rand() % (TAPE_HEAD + 1);
        uint8_t *p = malloc(k + 1);
        memcpy(p, h, k);
        const uint32_t size = rand() % 100000;
        if (tape_check(p, k, size, &from, &n, &whole) && n && from + n > size) bad++;
        free(p);
    }
    char f[TAPE_NAME];
    tape_name(f, 2026, 12, 30, 9, 5, 7);
    if (strcmp(f, "2026-12-30 09-05-07.wav") || !tape_when(f, w) || w[0] != 2026 || w[1] != 12 || w[2] != 30 || w[3] != 9 || w[4] != 5 || w[5] != 7) bad++, puts("name");
    if (tape_when("2026-13-30 09-05-07.wav", w) || tape_when("2026-12-30 09-05-07 Mum.wav", w) || tape_when("a.wav", w) || tape_when("", w)) bad++, puts("no date");
    for (int i = 0; i < 130; i++) { tape_name(f, 2026, 1, 1, 0, i * 37 % 130 / 60, i * 37 % 130 % 60); tape_enlist(&t, f, i); }
    if (t.n != TAPES || t.more != 30 || strcmp(t.t[0].file, "2026-01-01 00-02-09.wav") || strcmp(t.t[99].file, "2026-01-01 00-00-30.wav")) bad++, puts("order");
    for (int i = 1; i < t.n; i++) if (strcmp(t.t[i - 1].file, t.t[i].file) <= 0) bad++;
    tape_remove(&t, t.t[50].file); tape_remove(&t, "nothing");
    if (t.n != 99) bad++;
    printf("recordings: %d wrong\n", bad);
    return bad;
}
static int orders(void) // the saved order of a launcher that had more apps
{
    static const struct { const char *was, *is; } O[] = {
        { "", "9 1 2 5 8" }, { "dice 9 1 2 0 3 4 5 6 7 8", "dice 9 1 2 5 8" }, { "0 3 4 6 7", "9 1 2 5 8" },
        { "7 8 -6 dice -5 3 2 0 1 4 9", "8 dice -5 2 1 9" }, { "2 0 1 3 4 5 6 7 8", "9 2 1 5 8" }, { "0 -8 1 other 2 5 9", "8 1 other 2 5 9" } };
    int bad = 0;
    for (int i = 0; i < (int)(sizeof O / sizeof *O); i++) {
        char was[80], is[80] = "";
        order_t *o = ui_order();
        int n = 0;
        memset(o, 0, sizeof *o);
        strcpy(was, O[i].was);
        for (char *t = strtok(was, " "); t; t = strtok(0, " "), n++) { o->app[n].hidden = *t == '-'; t += *t == '-'; snprintf(o->app[n].id, 13, *t <= '9' ? "#%s" : "%s", t); }
        ui_shelf(&card);
        for (int k = 0; k < MAX_KNOWN && o->app[k].id[0]; k++) snprintf(is + strlen(is), sizeof is - strlen(is), "%s%s%s", k ? " " : "", o->app[k].hidden ? "-" : "", o->app[k].id + (o->app[k].id[0] == '#'));
        if (strcmp(is, O[i].is)) bad++, printf("order \"%s\" became \"%s\"\n", O[i].was, is);
    }
    memset(ui_order(), 0, sizeof(order_t));
    printf("orders: %d wrong\n", bad);
    return bad;
}
static int bake_every = 1, frames, stale;
static void step(void)
{
    ms += 1000 / 60.;
    deliver();
    tape_goes_on();
    paint(ui_frame(1 / 60.f, ms), fb);
    if (++frames % bake_every == 0) ui_prefetch(yes);
}
static void ppm(const char *path)
{
    static uint8_t o[SCR_W * SCR_H * 3];
    for (int k = 0; k < SCR_W * SCR_H; k++) { int q = fb[k]; o[k * 3] = (q >> 11) * 255 / 31; o[k * 3 + 1] = (q >> 5 & 63) * 255 / 63; o[k * 3 + 2] = (q & 31) * 255 / 31; }
    FILE *r = fopen(path, "wb"); fprintf(r, "P6 %d %d 255\n", SCR_W, SCR_H); fwrite(o, 1, sizeof o, r); fclose(r);
}
static int left;
static bool few(void) { return left-- > 0; }
void ui_open(int);
static const char SAY[] = "Right now the moon is about 384 thousand kilometres away. It moves on an oval path, so the distance changes from day to day. At its closest it comes within 357 thousand kilometres, and at its farthest it is about 407 thousand away. "
    "That is why some full moons look a little larger. Do you want to know when the next one is? Donaudampfschifffahrtsgesellschaftskapitaensmuetze is a word without a place to break.";
static int reading(void) // the messages of the voice server, and what is sent to it
{
    static const struct { const char *json; int what; const char *text; } M[] = {
        { "{\"type\":\"hello\",\"version\":1,\"transport\":\"websocket\",\"audio_params\":{\"format\":\"opus\",\"sample_rate\":24000},\"session_id\":\"ab-12\"}", HEARD_HELLO, "ab-12" },
        { "{\"type\": \"stt\", \"text\": \"What\\u2019s up?\", \"session_id\": \"x\"}", HEARD_QUESTION, "What's up?" },
        { "{\"type\":\"tts\",\"state\":\"start\"}", HEARD_START, "" }, { "{\"type\":\"tts\",\"state\":\"stop\"}", HEARD_STOP, "" },
        { "{\"type\":\"tts\",\"state\":\"sentence_start\",\"text\":\"\\ud83d\\ude0a It is 21\\u00b0C \\u2014 \\u201cwarm\\u201d \\u2600\\ufe0f\"}", HEARD_SENTENCE, "It is 21\1C - \"warm\"" },
        { "{\"type\":\"llm\",\"emotion\":\"happy\",\"text\":\"x\"}", HEARD_NOTHING, "" }, { "", HEARD_NOTHING, "" }, { "{\"type\":", HEARD_NOTHING, "" }, { "[1,2", HEARD_NOTHING, "" },
    };
    char t[60], u[100], k[40];
    int bad = 0;
    for (int i = 0; i < (int)(sizeof M / sizeof *M); i++) if (talk_message(M[i].json, t, sizeof t) != M[i].what || strcmp(t, M[i].text)) { printf("message %d: \"%s\"\n", i, t); bad++; }
    if (!talk_place("{\"server_time\":{\"timestamp\":1},\"firmware\":{\"url\":\"\"},\"websocket\":{\"url\":\"ws://192.168.1.20:8000/xiaozhi/v1/\",\"token\":\"\"}}", u, 100, k, 40) || strcmp(u, "ws://192.168.1.20:8000/xiaozhi/v1/") || k[0]) bad++, puts("place");
    if (talk_place("{\"websocket\":{\"url\":\"http://x/\"}}", u, 100, k, 40) || talk_place("{}", u, 100, k, 40) || talk_place("<html>", u, 100, k, 40)) bad++, puts("no place");
    static const struct { int in, lowest, highest; } L[] = { { 0, 0, 0 }, { 30, 1000, 1300 }, { 300, 11000, 13000 }, { 3000, 15000, 17000 }, { 32767, 16000, 32767 } };
    for (int k = 0; k < 5; k++) { // a steady tone of this height, for 3 seconds
        louder_t l = { 1, 0 };
        static short s[1440];
        int top = 0;
        for (int i = 0; i < 50; i++) { for (int j = 0; j < 1440; j++) s[j] = j / 40 % 2 ? L[k].in : -L[k].in; talk_louder(&l, s, 1440); }
        for (int j = 0; j < 1440; j++) if (abs(s[j]) > top) top = abs(s[j]);
        if (top < L[k].lowest || top > L[k].highest) bad++, printf("louder: %d became %d\n", L[k].in, top);
    }
    ear_t e = { 0 };
    int done = 0;
    for (int i = 0; i < 100 && !done; i++) { // a room, a knock, a word, a pause of 0.9 seconds, a word, and nothing more
        static short s[1440];
        const bool voice = i == 5 || (i >= 25 && i < 32) || (i >= 47 && i < 55);
        for (int j = 0; j < 1440; j++) s[j] = (j / 40 % 2 ? 1 : -1) * (voice ? 900 : 30 + rand() % 9);
        if (talk_ear(&e, s, 1440) == EAR_DONE) done = i;
    }
    if (done != 74) bad++, printf("the question was over at %d\n", done);
    printf("messages: %d wrong\n", bad);
    return bad;
}
static int clearing(void) // a second of noise, then a loud voice, a pause and a quiet voice, all in noise
{
    enum { ALL = 6 * 24000 / CLEAR_STEP * CLEAR_STEP };
    static short in[ALL], out[ALL];
    static const struct { float from, to, gain; } V[] = { { 1, 2, 6000 }, { 3, 6, 600 } };
    clear_t *c = malloc(clear_size());
    int bad = 0;
    for (int i = 0; i < ALL; i++) {
        const float t = i / 24000.f;
        float v = 0;
        for (int k = 0; k < 2; k++) if (t >= V[k].from && t < V[k].to && fmodf(t, .3f) < .2f) for (int h = 1; h < 20; h++) v += V[k].gain / h * sinf(6.2831853f * h * 140 * t); // syllables
        in[i] = v / 2 + rand() % 200 - 100;
    }
    memcpy(out, in, sizeof in);
    clear_start(c);
    for (int i = 0; i < ALL; i += 2048) clear_voice(c, out + i, ALL - i < 2048 ? ALL - i : 2048);
#define LOUD(s, from, to) ({ float sum = 0; for (int i = (from) * 24000; i < (int)((to) * 24000); i++) sum += (float)(s)[i] * (s)[i]; 10 * log10f(sum / (((to) - (from)) * 24000) + 1e-3f); })
    int top = 0;
    for (int i = 0; i < ALL; i++) if (abs(out[i]) > top) top = abs(out[i]);
    if (top < 14000 || top > 16500) bad++, printf("clear: the loudest is %d\n", top); // also in the first moment of a word
    if (LOUD(out, .3f, .9f) > LOUD(in, .3f, .9f) + 1) bad++, puts("clear: the noise before the first word was turned up");
    const float was = LOUD(in, 1.f, 2.f) - LOUD(in, 2.4f, 2.9f), is = LOUD(out, 1.f, 2.f) - LOUD(out, 2.4f, 2.9f);
    if (is < was + 8) bad++, printf("clear: %.0f dB between voice and noise became %.0f\n", was, is);
    const float late = LOUD(out, 5.1f, 5.9f) - LOUD(out, 1.f, 2.f);
    if (late < -16) bad++, printf("clear: the quiet voice is %.0f dB below the loud one\n", -late);
    memset(out, 0, sizeof out);
    clear_start(c);
    clear_voice(c, out, ALL);
    for (int i = 0; i < ALL; i++) if (out[i]) { bad++; puts("clear: silence is not silent"); break; }
    for (int i = 0; i < ALL; i++) out[i] = i / 100 % 2 ? 32767 : -32768;
    clear_start(c);
    clear_voice(c, out, ALL);
    small_t p = { 0 };
    clear_play(&p, out, ALL);
    for (int i = -60000; i < 60000; i++) if (clear_soft(i) > clear_soft(i + 1) || (abs(i) < 24000 && clear_soft(i) != i)) { bad++; puts("clear: bends wrongly"); break; }
    free(c);
    printf("clear: %d wrong\n", bad);
    return bad;
}
static int wishes(void) // the device tools: what the server asks, and what it is told
{
#define CALL(tool, args) "{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"self.timer." tool "\",\"arguments\":{" args "}}}}"
    static const struct { const char *json; int asked; double wait; const char *how; } W[] = {
        { "{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"capabilities\":{\"vision\":{\"url\":\"http://x\",\"token\":\"a\\\"b\"}}}}}", ASKED_HELLO, 0, 0 },
        { "{\"payload\":{\"method\":\"tools/list\",\"id\":2,\"jsonrpc\":\"2.0\"},\"type\":\"mcp\"}", ASKED_TOOLS, 0, 0 },
        { "{\"type\":\"mcp\",\"payload\":{\"id\":90001,\"method\":\"tools/call\",\"params\":{\"name\":\"self.audio_speaker.set_volume\",\"arguments\":{\"volume\":100}}}}", ASKED_OTHER, 0, 0 },
        { "{\"type\":\"mcp\",\"payload\":{\"method\":\"notifications/initialized\"}}", ASKED_NOTHING, 0, 0 }, { "{\"type\":\"mcp\"}", ASKED_NOTHING, 0, 0 }, { "{\"type\":\"tts\",\"state\":\"stop\"}", ASKED_NOTHING, 0, 0 },
        { CALL("list", ""), ASKED_WISH, 0, "No timer is set." },
        { CALL("change", "\"action\":\"pause\""), ASKED_WISH, 0, "Nothing was changed. No timer is set." },
        { CALL("start", "\"minutes\":10,\"name\":\"Pasta\""), ASKED_WISH, 0, "Started: Pasta, 10 min left." },
        { CALL("change", "\"action\":\"add\",\"minutes\":2"), ASKED_WISH, 60, "Now: Pasta, 11 min left." },
        { CALL("start", "\"hours\":1,\"minutes\":\"30\""), ASKED_WISH, 0, "Started: 1 h 30 min timer, 1 h 30 min left." },
        { CALL("start", "\"minutes\":0"), ASKED_WISH, 0, "Nothing was started: a timer can take 1 second to 23 hours, 59 minutes and 59 seconds." },
        { CALL("start", "\"hours\":24"), ASKED_WISH, 0, "Nothing was started: a timer can take 1 second to 23 hours, 59 minutes and 59 seconds." },
        { CALL("change", "\"action\":\"pause\""), ASKED_WISH, 0, "Nothing was changed: it is not clear which one is meant. 1: Pasta, 11 min left. 2: 1 h 30 min timer, 1 h 30 min left." },
        { CALL("change", "\"action\":\"pause\",\"timer\":\"pasta timer\""), ASKED_WISH, 0, "Now: Pasta, 11 min left, paused." },
        { CALL("change", "\"action\":\"pause\",\"timer\":1"), ASKED_WISH, 30, "It was like that already: Pasta, 11 min left, paused." },
        { CALL("change", "\"action\":\"resume\",\"timer\":\"1\""), ASKED_WISH, 0, "Now: Pasta, 11 min left." },
        { CALL("start", "\"minutes\":5"), ASKED_WISH, 0, "Started: 5 min timer, 5 min left." },
        { CALL("change", "\"action\":\"cancel\",\"timer\":\"15 minute timer\""), ASKED_WISH, 0, "Nothing was changed: no timer is called that. 1: Pasta, 11 min left. 2: 1 h 30 min timer, 1 h 29 min 30 s left. 3: 5 min timer, 5 min left." },
        { CALL("start", "\"seconds\":90,\"name\":\"Chicken \\\"thighs\\\" in the oven\""), ASKED_WISH, 0, "Started: Chicken \"thigh, 1 min 30 s left." },
        { CALL("start", "\"minutes\":1"), ASKED_WISH, 0, "Nothing was started: there is only room for four timers. 1: Pasta, 11 min left. 2: 1 h 30 min timer, 1 h 29 min 30 s left. 3: 5 min timer, 5 min left. 4: Chicken \"thigh, 1 min 30 s left." },
        { CALL("change", "\"action\":\"cancel\",\"timer\":\"5 minute\""), ASKED_WISH, 0, "Cancelled: 5 min timer, 5 min left." },
        { CALL("change", "\"action\":\"cancel\",\"timer\":\"chicken\""), ASKED_WISH, 0, "Cancelled: Chicken \"thigh, 1 min 30 s left." },
        { CALL("change", "\"action\":\"add\",\"timer\":\"2\",\"minutes\":1400"), ASKED_WISH, 0, "Nothing was added, because a timer can take at most a day: 1 h 30 min timer, 1 h 29 min 30 s left." },
        { CALL("change", "\"action\":\"explode\",\"timer\":\"2\""), ASKED_WISH, 0, "Nothing was changed: the action has to be pause, resume, cancel or add: 1 h 30 min timer, 1 h 29 min 30 s left." },
        { CALL("change", "\"action\":\"cancel\",\"timer\":\"All\""), ASKED_WISH, 0, "Cancelled all timers, 2 in number." },
        { CALL("start", "\"minutes\":3,\"name\":\"Tea\""), ASKED_WISH, 0, "Started: Tea, 3 min left." },
        { CALL("change", "\"action\":\"cancel\",\"timer\":\"steak\""), ASKED_WISH, 0, "Nothing was changed: no timer is called that. 1: Tea, 3 min left." },
        { CALL("change", "\"action\":\"cancel\""), ASKED_WISH, 0, "Cancelled: Tea, 3 min left." },
    };
    static char how[WISH_ANSWER], out[TALK_REPLY];
    FILE *f = getenv("REPLIES") ? fopen(getenv("REPLIES"), "w") : 0; // one answer a line, for a look with a real JSON reader
    int bad = 0;
    step();
    for (int i = 0; i < (int)(sizeof W / sizeof *W); i++) {
        wish_t w;
        int id = -1;
        ms += W[i].wait * 1000 - 1000 / 60.; step(); // to the moment
        const int asked = talk_asked(W[i].json, &id, &w);
        strcpy(how, "1.0.0");
        if (asked == ASKED_WISH) ui_wish(&w, how, sizeof how);
        if (asked != W[i].asked || (W[i].how && strcmp(how, W[i].how))) printf("wish %d: %d, \"%s\"\n", i, asked, how), bad++;
        const int n = talk_reply(out, sizeof out, "ab-12", asked, id, how);
        if (!n != (asked == ASKED_NOTHING) || (n && n != (int)strlen(out))) printf("wish %d: a reply of %d\n", i, n), bad++;
        if (f && n) fprintf(f, "%s\n", out);
        if (n > TALK_REPLY - 300) printf("wish %d: the reply hardly fits, %d\n", i, n), bad++;
    }
    if (f) fclose(f);
    printf("wishes: %d wrong\n", bad);
    return bad;
}
static int networks(void) // the remembered Wi-Fi networks
{
    logins_t l = { 0 };
    int bad = 0;
    for (int i = 0; i < 8; i++) { login_t a = { "", "password" }; snprintf(a.ssid, 33, "net%d", i); if (!logins_first(&l, &a)) bad++; }
    if (l.n != MAX_LOGINS || strcmp(l.login[0].ssid, "net7") || strcmp(l.login[MAX_LOGINS - 1].ssid, "net2")) bad++; // the oldest two made room
    if (logins_first(&l, &l.login[0])) bad++;
    if (!logins_first(&l, &l.login[3]) || strcmp(l.login[0].ssid, "net4") || strcmp(l.login[1].ssid, "net7") || l.n != MAX_LOGINS) bad++;
    login_t other = { "net4", "another one" };
    if (!logins_first(&l, &other) || l.n != MAX_LOGINS || strcmp(l.login[0].password, "another one")) bad++;
    logins_remove(&l, "net4"); logins_remove(&l, "nowhere");
    if (l.n != MAX_LOGINS - 1 || logins_find(&l, "net4") >= 0 || logins_find(&l, "net7") || l.login[l.n].password[0] || !logins_sound(&l)) bad++;
    while (l.n) logins_remove(&l, l.login[0].ssid);
    if (l.login[0].ssid[0] || !logins_sound(&l)) bad++;
    l.n = 1; if (logins_sound(&l)) bad++;
    l.n = 99; if (logins_sound(&l)) bad++;
    printf("networks: %d wrong\n", bad);
    return bad;
}
static int fuzz(int seed, const char *dir) // random fingers, tilt and time; the picture must never go stale
{
    int bad = 0, shot = 0;
    srand(seed);
    for (int i = 0; i < 700; i++) {
        float x = rand() % SCR_W, y = rand() % SCR_H, tx = rand() % SCR_W, ty = rand() % SCR_H;
        int kind = rand() % 10, hold = kind == 0 ? 40 : 1 + rand() % 14;
        if (kind < 5) tx = x, ty = y;
        if (kind == 9) { x = 184; tx = 184; y = 440; ty = 150; }
        if (rand() % 8 == 0) { net.state = rand() % 7; net.naps = rand() % 9; for (int k = 0; k < 9; k++) { net.ap[k].saved = rand() % 2; net.ap[k].rssi = rand() % 4 ? -50 - rand() % 40 : 0; } net.find = rand() % 4; net.ntowns = rand() % 3; net.scanning = rand() % 2; net.has_weather = rand() % 2; net.weather.code = rand() % 100; }
        if (rand() % 12 == 0) { extern void ui_keys(int); ui_open(APP_SETTINGS); ui_keys(rand() % 3); }
        if (rand() % 6 == 0) { extern void ui_page(int); ui_page(7 + rand() % 9); }
        if (rand() % 10 == 0) net.update = (update_t){ .state = rand() % 7, .percent = rand() % 101, .release = { .version = 8 + rand() % 3, .name = "1.1.0", .note = { "One", "Two" } }, .why = "Why" };
        if (rand() % 12 == 0) { int a = (int[]){ APP_SETTINGS, APP_WEATHER, APP_ASSISTANT, APPS, APPS }[rand() % 5]; if (a < APPS || card.n) ui_open(a); }
        if (rand() % 9 == 0) { extern void ui_timer(int, const char *); ui_timer(1 + rand() % 40, rand() % 2 ? "Tea" : ""); }
        if (rand() % 7 == 0) ui_open(APP_TIMER);
        if (rand() % 9 == 0) {
            wish_t w = { rand() % 3, 0, rand() % 400 };
            char how[WISH_ANSWER];
            strcpy(w.timer, (const char *[]){ "", "Tea", "1", "3", "all", "Oven" }[rand() % 6]); strcpy(w.action, (const char *[]){ "pause", "resume", "add", "cancel" }[rand() % 4]);
            ui_wish(&w, how, sizeof how);
        }
        if (rand() % 7 == 0) ui_open(APP_RECORDER);
        if (rand() % 30 == 0) tapes_there(rand() % 12);
        if (rand() % 25 == 0) { rec.card = !rec.card; rec.known = false; tapes = on_card = (tapes_t){ 0 }; rec.state = TAPE_RESTS; }
        if (rand() % 12 == 0) rec.why = "The card is full. This much is saved.";
        if (rand() % 12 == 0) env.hour = rand() % 24, tape_do(&(tape_order_t){ rec.state == TAPE_RESTS ? TAPE_RECORD : TAPE_STOP, 0, 0, "" });
        if (rand() % 40 == 0) ms += rand() % 200000;
        if (rand() % 5 == 0) { talk.state = rand() % 6; talk.level = rand() % 100 / 100.f; talk.why = "The server hung up."; talk.replay = rand() % 2; const char *a = SAY + rand() % 200; strcpy(talk.heard, rand() % 3 ? "How far away is the moon right now?" : ""); strcpy(talk.said, rand() % 3 ? a : ""); talk.now = talk.said[0] ? rand() % strlen(a) : 0; strcpy(ui_server, rand() % 5 ? "192.168.1.20" : ""); }
        if (rand() % 25 == 0 && ui_card_idle()) { while (ngiven) free(given[--ngiven]); int k = card.n; card.n = rand() % 2 && getenv("APP"); card.state = card.n ? CARD_READY : rand() % 2; (void)k; ui_shelf(&card); if (lib) dlclose(lib); lib = 0; wanted = -1; }
        ui_down(x, y, ms);
        for (int k = 1; k <= hold; k++) { if (kind >= 5) ui_move(x + (tx - x) * k / hold, y + (ty - y) * k / hold, ms); left = rand() % 3; ms += 1000 / 60.; deliver(); tape_goes_on(); paint(ui_frame(1 / 60.f, ms), fb); ui_prefetch(few); }
        if (rand() % 20) ui_up();
        if (rand() % 6 == 0) { env.light[0] = (rand() % 21 - 10) / 10.f; env.light[1] = (rand() % 21 - 10) / 10.f; env.tilt[0] = env.light[0]; }
        if (rand() % 6 == 0) { env.min = rand() % 60; env.hour = rand() % 24; env.battery = rand() % 101 - 1; }
        for (int k = rand() % 60; k-- > 0;) { left = rand() % 3; ms += 1000 / 60.; deliver(); tape_goes_on(); paint(ui_frame(1 / 60.f, ms), fb); ui_prefetch(few); }
        paint(ui_frame(0, ms), fb); // lifting the finger changes the lens at once
        memcpy(full, fb, sizeof fb);
        ui_redraw(); paint(ui_frame(0, ms), full);
        long d = 0;
        for (int k = 0; k < SCR_W * SCR_H; k++) { int a = full[k], b = fb[k]; d += abs((a >> 11) - (b >> 11)) > 3 || abs((a >> 5 & 63) - (b >> 5 & 63)) > 6 || abs((a & 31) - (b & 31)) > 3; }
        if (d > 3) { printf("step %d: %ld stale pixels\n", i, d); bad++; if (shot < 3) { char p[300]; snprintf(p, 300, "%s/bad%d.ppm", dir, shot++); ppm(p); memcpy(fb, full, sizeof fb); snprintf(p, 300, "%s/good%d.ppm", dir, shot - 1); ppm(p); } }
        memcpy(fb, full, sizeof fb);
        ui_up();
    }
    printf("fuzz %d: %d of 700 stale, at most %d areas, %d operations\n", seed, bad, most_rects, most_ops);
    return bad;
}
int main(int c, char **v)
{
    FILE *f = fopen(v[1], "rb");
    fseek(f, 0, 2); long n = ftell(f); rewind(f);
    void *d = aligned_alloc(64, (n + 63) & ~63);
    if (fread(d, 1, n, f) != (size_t)n) return 1;
    fclose(f);
    static uint8_t letters[600000];
    char near[300];
    snprintf(near, sizeof near, "%.*skeys.bin", (int)(strrchr(v[1], '/') ? strrchr(v[1], '/') - v[1] + 1 : 0), v[1]); // beside assets.bin
    if (!(f = fopen(near, "rb")) || !fread(letters, 1, sizeof letters, f)) return puts("no keys.bin"), 1;
    fclose(f);
    if (c > 4) bake_every = atoi(v[4]);
    env = (env_t){ 2026, 12, 28, 21, 8, 1798492080, 78, false, { 0, 0 }, { 0, 0 }, "", 9, "1.0.0", true, false, 21400 };
    static const int T[HOURS] = { 180, 190, 210, 200, 170, 150 };
    place = (town_t){ "Lisbon", "Lisbon, Portugal", 38.7f, -9.1f, false };
    net = (net_t){ .state = NET_ON, .ssid = "Home", .has_weather = true, .weather = { 18, 21, 12, 14, 2, true, .hours = HOURS } };
    for (int i = 0; i < HOURS; i++) { net.weather.hour[i] = 15 + i; net.weather.tenths[i] = T[i]; }
    if (!ui_init(d, letters, grab)) return puts("bad assets"), 1;
    printf("memory %zu KB\n", used >> 10);
    if (orders()) return 1;
    card_in();
    if (reading() || wishes() || networks() || taping() || clearing()) return 1;
    strcpy(ui_server, "192.168.1.20");
    if (!strncmp(v[2], "fuzz", 4)) return fuzz(atoi(v[2] + 4), v[3]) != 0;
    f = fopen(v[2], "r");
    char line[80], cmd; float a[3], x = 0, y = 0; int bad = 0; char path0[300];
    static const char *const AP[7] = { "Home", "Attic 2G", "Café Wi-Fi", "A rather long network name 12345", "Guests", "Printer", "Next door" };
    for (int i = 0; i < 7; i++) { strcpy(net.ap[i].ssid, AP[i]); net.ap[i].rssi = -45 - i * 8; net.ap[i].open = i == 2 || i == 4; net.ap[i].saved = !i || i == 3; }
    strcpy(net.ap[7].ssid, "My phone"); net.ap[7].saved = true;
    net.town[0] = (town_t){ "Chicago", "Illinois, United States", 41.85f, -87.65f, true }; net.town[1] = (town_t){ "Chicago Heights", "Illinois, United States", 41.5f, -87.6f, true }; net.ntowns = 2;
    while (fgets(line, sizeof line, f)) {
        a[0] = a[1] = a[2] = 0;
        if (sscanf(line, "%c %f %f %f", &cmd, a, a + 1, a + 2) < 1) continue;
        if (cmd == 'F') for (int i = 0; i < a[0]; i++) step();
        if (cmd == 'D') ui_down(x = a[0], y = a[1], ms);
        if (cmd == 'U') ui_up();
        if (cmd == 'L') { env.tilt[0] = env.light[0] = a[0]; env.tilt[1] = env.light[1] = a[1]; }
        if (cmd == 'T') { extern void ui_open(int); ui_open((int)a[0]); }
        if (cmd == 'M') { int k = (int)round(a[2] / 16.7); for (int i = 1; i <= k; i++) { ui_move(x + (a[0] - x) * i / k, y + (a[1] - y) * i / k, ms); step(); } x = a[0]; y = a[1]; }
        if (cmd == 'N') { net.state = (int)a[0]; net.naps = (int)a[1]; net.find = (int)a[2]; net.scanning = false; net.ntowns = net.find == FIND_DONE ? 2 : 0; }
        if (cmd == 'G') { extern void ui_page(int); ui_page((int)a[0]); }
        if (cmd == 'V') { net.update = (update_t){ .state = (int)a[0], .percent = (int)a[1], .release = { .version = (int)a[2] + 1, .name = "1.1.0", .note = { "Settings scroll, with more to choose", "New launchers install over Wi-Fi" } }, .why = "The download broke off." }; }
        if (cmd == 'C') { place.name[0] = 0; net.has_weather = false; }
        if (cmd == 'W') { net.has_weather = true; net.weather.code = (int)a[0]; net.weather.day = a[1] > 0; net.weather.temp = a[2]; }
        if (cmd == 'Q') { talk.state = (int)a[0]; talk.level = a[1]; talk.why = a[2] < 0 ? "I didn\2t catch that." : "The server didn\2t answer."; talk.replay = a[2] < 0; strcpy(talk.heard, a[2] > 0 ? "How far away is the moon right now?" : ""); talk.said[0] = 0; talk.now = 0; if (a[2] > 1) { snprintf(talk.said, sizeof talk.said, "%s", SAY); talk.now = a[2]; } }
        if (cmd == 'A') { char w[TALK_SERVER] = ""; sscanf(line, "A %47s", w); strcpy(ui_server, w); }
        if (cmd == 'I') { extern void ui_timer(int, const char *); char w[20] = ""; sscanf(line, "I %*d %14s", w); ui_timer((int)a[0], w); }
        if (cmd == 'K') { wish_t w = { WISH_START, 0, (int)a[0] }; char how[WISH_ANSWER]; sscanf(line, "K %*d %14s", w.timer); ui_wish(&w, how, sizeof how); }
        if (cmd == 'R') { if (a[0] < 0) { rec = (rec_t){ 0 }; tapes = (tapes_t){ 0 }; } else tapes_there((int)a[0]); }
        if (cmd == 'Y') { rec.state = TAPE_RESTS; rec.why = "The card is full. This much is saved."; }
        if (cmd == 'Z') { settings_t s = ui_settings(); s.bell = a[0] > 0; s.twelve = a[1] > 0; ui_load(&s); }
        if (cmd == 'B') ui_home();
        if (cmd == 'E') ui_anywhere = a[0] > 0;
        if (cmd == 'X') ms += a[0] * 1000;
        if (cmd == 'J') for (int i = 0; i < a[0]; i++) { if (ui_wants_motion()) ui_motion(1.4f, .3f, 0, 1 / 60.f); step(); }
        if (cmd == 'P') { char n[80]; sscanf(line, "P %79s", n); snprintf(path0, sizeof path0, "%s/%s.ppm", v[3], n); ppm(path0); }
        if (cmd != 'S') continue;
        char name[40], path[300];
        sscanf(line, "S %39s", name);
        snprintf(path, sizeof path, "%s/%s.rgba", v[3], name);
        static uint8_t want[SCR_W * SCR_H * 4], got[SCR_W * SCR_H * 3];
        FILE *r = fopen(path, "rb");
        if (!r || fread(want, 1, sizeof want, r) != sizeof want) return printf("no %s\n", path), 1;
        fclose(r);
        double e = 0; long big = 0;
        for (int k = 0; k < SCR_W * SCR_H; k++) {
            int q = fb[k], C[3] = { (q >> 11) * 255 / 31, (q >> 5 & 63) * 255 / 63, (q & 31) * 255 / 31 }, m = 0;
            for (int j = 0; j < 3; j++) { int z = abs(C[j] - want[k * 4 + j]); e += z; if (z > m) m = z; got[k * 3 + j] = C[j]; }
            big += m > 48;
        }
        // the whole screen again, with nothing carried over
        ui_redraw(); memcpy(full, fb, sizeof fb);
        paint(ui_frame(0, ms), full);
        long diff = 0; for (int k = 0; k < SCR_W * SCR_H; k++) { int a = full[k], b = fb[k]; diff += abs((a >> 11) - (b >> 11)) > 2 || abs((a >> 5 & 63) - (b >> 5 & 63)) > 4 || abs((a & 31) - (b & 31)) > 2; } // stored edges may round differently
        stale += diff != 0;
        double p = big * 100. / (SCR_W * SCR_H);
        printf("%-13s mean error %.2f, %.2f%% differ visibly, %ld stale pixels%s\n", name, e / sizeof got, p, diff, p > 1.5 || diff ? "  <<" : "");
        bad += p > 1.5;
        snprintf(path, sizeof path, "%s/%s.ppm", v[3], name);
        r = fopen(path, "wb"); fprintf(r, "P6 %d %d 255\n", SCR_W, SCR_H); fwrite(got, 1, sizeof got, r); fclose(r);
    }
    printf("%d frames, at most %d areas and %d operations, %d shots differ, %d stale\n", frames, most_rects, most_ops, bad, stale);
    return bad || stale;
}
