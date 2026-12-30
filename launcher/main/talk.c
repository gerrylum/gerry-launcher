// The assistant's task: finds the voice server, sends it the question as sound and plays the answer.
// The server is xiaozhi-esp32-server (or anything that speaks its protocol, version 1): it understands the speech,
// asks the language model, which may search the web, and reads the answer out. Keys and accounts stay there.
#include "talk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_transport.h"
#include "esp_transport_ssl.h"
#include "esp_transport_tcp.h"
#include "esp_transport_ws.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "opus.h"
#include "speaker.h"

#define FRAME (SOUND_HZ * 60 / 1000) // the server wants 60 ms at a time
#define MOST (SOUND_HZ * 120 / 1000) // the longest there is
#define PACKET 4096
#define SECOND 1000000LL
static const char *TAG = "talk";
static const char *version(void) { const char *v = esp_app_get_description()->version, *s = strrchr(v, ' '); return s ? s + 1 : "1"; } // like "16 1.1.6", see CMakeLists.txt
static QueueHandle_t box;
static SemaphoreHandle_t lock;
EXT_RAM_BSS_ATTR static talk_t now;     // guarded by lock, as are the next lines
static bool changed, place_new;
static char server[TALK_SERVER], network[33];
EXT_RAM_BSS_ATTR static talk_place_t place;
static wish_t wish;                     // what the server wants of the timers, also guarded by lock, as are the next two
static enum { WISH_NONE, WISH_NEW, WISH_TAKEN, WISH_DONE } wish_state;
EXT_RAM_BSS_ATTR static char granted[WISH_ANSWER];
#define SET(...) do { xSemaphoreTake(lock, portMAX_DELAY); __VA_ARGS__; changed = true; xSemaphoreGive(lock); } while (0)

// only used by the task
static esp_transport_handle_t link_, under; // the connection, and what it runs on
static OpusEncoder *enc;
static OpusDecoder *dec;
static char *in;                        // a message
static int in_n;
static int16_t *pcm, *out;              // from the microphone; to be played
static int out_n, out_at;
static char id[18], session[64], used[TALK_SERVER];
static int64_t since, voice_at;         // when this state began; when the server last heard somebody
static bool all_said;
static int wish_id;                     // the number the server gave its request
static louder_t loud;
static ear_t ear;
static int64_t silence_at;              // when the next piece of silence is due
#define KEPT 80000                      // 25 seconds of sound for the server
static uint8_t *kept;                   // what was sent: a length in two bytes, then the sound, and so on
static int kept_n, kept_at = -1;        // -1: it is not being played

/* ---------- called from the screens ---------- */
bool talk_read(talk_t *o)
{
    bool c = false;
    if (!lock || xSemaphoreTake(lock, 0) != pdTRUE) return false;
    if (changed) { *o = now; changed = false; c = true; }
    xSemaphoreGive(lock);
    return c;
}
void talk_server(const char *address, const talk_place_t *known)
{
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    strlcpy(server, address, sizeof server);
    if (known) place = *known; else { memset(&place, 0, sizeof place); place_new = true; } // another server
    xSemaphoreGive(lock);
}
void talk_network(const char *ssid)
{
    if (!lock || xSemaphoreTake(lock, 0) != pdTRUE) return; // next time, then
    strlcpy(network, ssid, sizeof network);
    xSemaphoreGive(lock);
}
bool talk_found(talk_place_t *out)
{
    if (!lock || xSemaphoreTake(lock, 0) != pdTRUE) return false;
    const bool n = place_new;
    if (n) { *out = place; place_new = false; }
    xSemaphoreGive(lock);
    return n;
}
void talk_ask(int what) { if (box) xQueueSend(box, &what, 0); }

bool talk_wish(wish_t *w)
{
    if (!lock || xSemaphoreTake(lock, 0) != pdTRUE) return false;
    const bool yes = wish_state == WISH_NEW;
    if (yes) { *w = wish; wish_state = WISH_TAKEN; }
    xSemaphoreGive(lock);
    return yes;
}
void talk_granted(int turn, const char *how)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (wish_state == WISH_TAKEN && wish.turn == turn) { strlcpy(granted, how, sizeof granted); wish_state = WISH_DONE; }
    xSemaphoreGive(lock);
}

/* ---------- the connection ---------- */
static void no_wish(void) { xSemaphoreTake(lock, portMAX_DELAY); wish_state = WISH_NONE; xSemaphoreGive(lock); } // also one that nobody has taken yet
static void go(int state) { since = esp_timer_get_time(); SET(now.state = state; now.level = 0; now.why = 0); }
static void hang_up(void)
{
    if (link_) { esp_transport_close(link_); esp_transport_destroy(link_); esp_transport_destroy(under); }
    link_ = under = 0;
    in_n = 0;
    session[0] = 0;
    no_wish();
}
static void speaker_wait(void) { for (int i = 0; i < 300 && speaker_lent(); i++) vTaskDelay(pdMS_TO_TICKS(10)); } // the recorder finishes first
static void quiet(void) { speaker_listen(false); speaker_hush(); out_n = out_at = 0; kept_at = -1; }
static void fail(const char *why)
{
    ESP_LOGW(TAG, "%s", why);
    quiet();
    hang_up();
    since = esp_timer_get_time();
    SET(now.state = TALK_FAILED; now.level = 0; now.why = why);
}
static bool tell(const char *json)
{
    char s[256]; // a copy, as the text is scrambled in place while it is sent, and constants lie in flash
    int n = strlcpy(s, json, sizeof s);
    return link_ && n < (int)sizeof s && esp_transport_ws_send_raw(link_, WS_TRANSPORT_OPCODES_TEXT | WS_TRANSPORT_OPCODES_FIN, s, n, 3000) >= 0;
}
static bool microphone(const char *state)
{
    char s[160];
    snprintf(s, sizeof s, "{\"session_id\":\"%s\",\"type\":\"listen\",\"state\":\"%s\",\"mode\":\"auto\"}", session, state);
    return tell(s);
}
static void reply(int asked, int id, const char *text) // to a request about the device tools
{
    EXT_RAM_BSS_ATTR static char s[TALK_REPLY];
    const int n = talk_reply(s, sizeof s, session, asked, id, text);
    if (n && link_ && esp_transport_ws_send_raw(link_, WS_TRANSPORT_OPCODES_TEXT | WS_TRANSPORT_OPCODES_FIN, s, n, 3000) < 0) ESP_LOGW(TAG, "a reply got lost"); // reading notices what is wrong
}
static bool tools(void) // true if the message was about them
{
    wish_t w;
    int id = 0;
    const int asked = talk_asked(in, &id, &w);
    if (asked == ASKED_NOTHING) return false;
    if (asked != ASKED_WISH) { reply(asked, id, version()); return true; }
    ESP_LOGI(TAG, "wish %d: \"%s\" %s %d s", w.what, w.timer, w.action, w.seconds);
    if (now.state != TALK_THINKING && now.state != TALK_SPEAKING) { reply(asked, id, "Nothing was done, because the person stopped this."); return true; }
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool busy = wish_state != WISH_NONE;
    if (!busy) { w.turn = wish.turn + 1; wish = w; wish_state = WISH_NEW; wish_id = id; }
    xSemaphoreGive(lock);
    if (busy) reply(asked, id, "Nothing was done, because the device was still busy with the last request. Try once more.");
    return true;
}
static void grant(void) // passes on what became of a wish
{
    EXT_RAM_BSS_ATTR static char how[WISH_ANSWER];
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool yes = wish_state == WISH_DONE;
    if (yes) { strcpy(how, granted); wish_state = WISH_NONE; }
    xSemaphoreGive(lock);
    if (yes) { ESP_LOGI(TAG, "%s", how); reply(ASKED_WISH, wish_id, how); }
}
// One whole message. 1: there is one, and it is text; 2: sound; 0: not yet; -1: the connection is gone
static int receive(int wait_ms)
{
    static bool text;
    if (!in_n) {
        int r = esp_transport_poll_read(link_, wait_ms);
        if (r <= 0) return r;
    }
    for (;;) {
        int n = esp_transport_read(link_, in + in_n, PACKET - 1 - in_n, 3000);
        if (n < 0) return -1;
        int op = esp_transport_ws_get_read_opcode(link_), all = esp_transport_ws_get_read_payload_len(link_);
        if (op == WS_TRANSPORT_OPCODES_CLOSE) return -1;
        if (op != WS_TRANSPORT_OPCODES_TEXT && op != WS_TRANSPORT_OPCODES_BINARY && op != WS_TRANSPORT_OPCODES_CONT) return 0; // a ping, which was answered
        if (!n && all) return -1; // stopped in the middle
        if (op != WS_TRANSPORT_OPCODES_CONT) text = op == WS_TRANSPORT_OPCODES_TEXT;
        in_n += n;
        if (in_n < all && in_n < PACKET - 1) continue;
        if (in_n < all) { // longer than anything this needs: skip the rest of it
            static char bin[128];
            for (int left = all - in_n; left > 0;) { int k = esp_transport_read(link_, bin, left < (int)sizeof bin ? left : (int)sizeof bin, 3000); if (k <= 0) return -1; left -= k; }
            in_n = 0;
            return 0;
        }
        in[in_n] = 0;
        return text ? 1 : 2;
    }
}
static bool where(char *url, size_t nurl, char *token, size_t ntoken) // the server's small web page says where to connect
{
    char page[100], body[160];
    snprintf(page, sizeof page, strchr(used, ':') ? "http://%s/xiaozhi/ota/" : "http://%s:8003/xiaozhi/ota/", used);
    const esp_http_client_config_t c = { .url = page, .method = HTTP_METHOD_POST, .timeout_ms = 6000, .user_agent = "glass-launcher" };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return false;
    int n = snprintf(body, sizeof body, "{\"application\":{\"name\":\"glass-launcher\",\"version\":\"%.12s\"},\"board\":{\"type\":\"glass-launcher\"}}", version());
    esp_http_client_set_header(h, "Content-Type", "application/json");
    esp_http_client_set_header(h, "Device-Id", id);
    esp_http_client_set_header(h, "Client-Id", id);
    int got = -1, status = 0;
    esp_err_t e = esp_http_client_open(h, n);
    if (e == ESP_OK && esp_http_client_write(h, body, n) == n && esp_http_client_fetch_headers(h) >= 0) {
        status = esp_http_client_get_status_code(h);
        got = esp_http_client_read_response(h, in, PACKET - 1);
    }
    esp_http_client_cleanup(h);
    ESP_LOGI(TAG, "server: %s, status %d, %d bytes", esp_err_to_name(e), status, got);
    if (got < 0 || status != 200) return false;
    in[got] = 0;
    return talk_place(in, url, nurl, token, ntoken);
}
static const char *call(char *url, const char *token) // url is taken apart. Why it did not work, or 0
{
    char auth[310], headers[120];
    const bool safe = url[2] == 's';
    char *host = strstr(url, "//") + 2, *path = strchr(host, '/'), *colon;
    char way[100];
    strlcpy(way, path ? path : "/", sizeof way);
    if (path) *path = 0;
    colon = strchr(host, ':');
    int port = colon ? atoi(colon + 1) : safe ? 443 : 80;
    if (colon) *colon = 0;
    under = safe ? esp_transport_ssl_init() : esp_transport_tcp_init();
    link_ = under ? esp_transport_ws_init(under) : 0;
    if (!link_) { if (under) esp_transport_destroy(under); under = 0; return "Not enough memory."; }
    if (safe) esp_transport_ssl_crt_bundle_attach(under, esp_crt_bundle_attach);
    snprintf(headers, sizeof headers, "Protocol-Version: 1\r\nDevice-Id: %s\r\nClient-Id: %s\r\n", id, id);
    snprintf(auth, sizeof auth, "Bearer %s", token);
    esp_transport_ws_set_path(link_, way);
    esp_transport_ws_set_headers(link_, headers);
    if (token[0]) esp_transport_ws_set_auth(link_, auth);
    if (esp_transport_connect(link_, host, port, safe ? 10000 : 6000) < 0 || esp_transport_ws_get_upgrade_request_status(link_) != 101) return "The voice server didn\2t answer.";
    if (!tell("{\"type\":\"hello\",\"version\":1,\"features\":{\"mcp\":true},\"transport\":\"websocket\",\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,\"channels\":1,\"frame_duration\":60}}")) return "The connection broke.";
    for (int64_t end = esp_timer_get_time() + 10 * SECOND; esp_timer_get_time() < end;) {
        int r = receive(200);
        if (r < 0) return "The server hung up.";
        if (r == 1 && talk_message(in, session, sizeof session) == HEARD_HELLO) {
            in_n = 0;
            if (strpbrk(session, "\"\\")) session[0] = 0;
            voice_at = esp_timer_get_time();
            opus_decoder_ctl(dec, OPUS_RESET_STATE);
            return 0;
        }
        if (r == 1) tools(); // some servers ask for them before they say hello
        if (r) in_n = 0;
    }
    return "The server didn\2t say hello.";
}
static const char *connect_(void) // why it did not work, or 0
{
    EXT_RAM_BSS_ATTR static talk_place_t known, found;
    char url[160];
    xSemaphoreTake(lock, portMAX_DELAY);
    strcpy(used, server);
    known = place;
    strcpy(found.ssid, network);
    xSemaphoreGive(lock);
    if (!used[0]) return "There is no server yet.";
    if (known.url[0]) {
        const char *why = call(strcpy(url, known.url), known.token);
        if (!why) return 0;
        ESP_LOGW(TAG, "the known place: %s", why);
        hang_up();
        if (strcmp(found.ssid, known.ssid)) return why;
    }
    if (!where(found.url, sizeof found.url, found.token, sizeof found.token)) return "The server didn\2t answer.";
    if (known.url[0] && !strcmp(found.url, known.url) && !strcmp(found.token, known.token)) return "The voice server didn\2t answer.";
    const char *why = call(strcpy(url, found.url), found.token);
    if (why) return why;
    if (strncmp(found.url, "wss://", 6)) memset(&found, 0, sizeof found); // only works here
    xSemaphoreTake(lock, portMAX_DELAY);
    if (!strcmp(used, server) && memcmp(&found, &place, sizeof place)) { place = found; place_new = true; }
    xSemaphoreGive(lock);
    return 0;
}

/* ---------- a question and its answer ---------- */
static bool wants_out(void) // the person changed their mind while this was waiting for the network
{
    int what;
    while (xQueueReceive(box, &what, 0)) if (what == ASK_STOP || what == ASK_LEAVE) return true;
    return false;
}
static void begin(void)
{
    int64_t t = esp_timer_get_time();
    const bool interrupts = now.state == TALK_SPEAKING || now.state == TALK_THINKING;
    quiet();
    SET(now.state = TALK_JOINING; now.why = 0; now.heard[0] = now.said[0] = 0; now.now = 0; now.replay = false);
    since = t;
    // After two silent minutes the server says goodbye, so a new call comes before that. A changed address needs one too
    xSemaphoreTake(lock, portMAX_DELAY);
    bool other = strcmp(used, server);
    xSemaphoreGive(lock);
    if (link_ && (other || t - voice_at > 100 * SECOND)) hang_up();
    for (int go_on = 0; go_on < 2; go_on++) { // an old connection may have ended unnoticed
        if (!link_) {
            const char *why = connect_();
            if (why) { if (wants_out()) { hang_up(); go(TALK_IDLE); } else fail(why); return; }
            go_on = 1;
        } else if (interrupts) { char s[100]; snprintf(s, sizeof s, "{\"session_id\":\"%s\",\"type\":\"abort\"}", session); tell(s); }
        // "start" makes the server take the silence before the question for a question. "detect" without a word ends that: now it waits for a voice
        if (microphone("start") && microphone("detect")) break;
        hang_up();
        if (go_on) { fail("The connection broke."); return; }
    }
    if (wants_out()) { go(TALK_IDLE); return; }
    opus_encoder_ctl(enc, OPUS_RESET_STATE);
    all_said = false;
    kept_n = 0;
    loud = (louder_t){ 1, 0 };
    ear = (ear_t){ 0 };
    speaker_wait();
    speaker_listen(true);
    since = esp_timer_get_time();
}
static bool send_sound(const uint8_t *s, int n)
{
    uint8_t p[400]; // a copy, as it is scrambled in place
    memcpy(p, s, n);
    return esp_transport_ws_send_raw(link_, WS_TRANSPORT_OPCODES_BINARY | WS_TRANSPORT_OPCODES_FIN, (char *)p, n, 2000) >= 0;
}
// The question goes out in one piece when it is over. Sent while it is spoken, the server would take every pause for its
// end, and what is said after the pause makes it drop the answer. What comes at once has no pauses, by its clock.
static void ask(void)
{
    speaker_listen(false);
    ESP_LOGI(TAG, "question: %d bytes", kept_n);
    for (int at = 0; at < kept_n;) {
        const int n = kept[at] << 8 | kept[at + 1];
        if (!send_sound(kept + at + 2, n)) { fail("The connection broke."); return; }
        at += 2 + n;
    }
    silence_at = esp_timer_get_time();
    go(TALK_THINKING);
}
static void silence(void) // tells the server, after all of the question, that it is over
{
    uint8_t packet[400];
    memset(pcm, 0, FRAME * 2);
    int n = opus_encode(enc, pcm, FRAME, packet, sizeof packet);
    if (n > 0 && !send_sound(packet, n)) fail("The connection broke.");
    silence_at += 60000;
}
static void hear(void) // keeps what the microphone picks up
{
    uint8_t packet[400];
    while (speaker_heard(pcm, FRAME)) {
        const int what = talk_ear(&ear, pcm, FRAME);
        talk_louder(&loud, pcm, FRAME);
        int n = opus_encode(enc, pcm, FRAME, packet, sizeof packet);
        if (n > 0 && what != EAR_LONG_PAUSE && kept_n + 2 + n <= KEPT) { kept[kept_n] = n >> 8; kept[kept_n + 1] = n; memcpy(kept + kept_n + 2, packet, n); kept_n += 2 + n; }
        if (now.state == TALK_JOINING) go(TALK_LISTENING);
        float l = speaker_loudness();
        SET(now.level = l);
        if (what == EAR_DONE) { ask(); return; }
    }
}
static void add_sentence(const char *s)
{
    int n = strlen(now.said);
    if (!s[0]) return;
    SET(if (n + strlen(s) + 2 < sizeof now.said) { if (n) now.said[n++] = ' '; now.now = n; strcpy(now.said + n, s); } now.state = TALK_SPEAKING);
}
static void message(void)
{
    EXT_RAM_BSS_ATTR static char text[600];
    if (tools()) return;
    int what = talk_message(in, text, sizeof text);
    const int state = now.state;
    const bool waiting = state == TALK_THINKING || state == TALK_SPEAKING;
    if (what == HEARD_QUESTION && (state == TALK_LISTENING || state == TALK_THINKING) && text[0]) {
        speaker_listen(false);
        voice_at = esp_timer_get_time();
        go(TALK_THINKING);
        SET(strlcpy(now.heard, text, sizeof now.heard));
    }
    if (what == HEARD_SENTENCE && waiting) { if (state == TALK_THINKING) since = esp_timer_get_time(); add_sentence(text); }
    if (what == HEARD_STOP && waiting && now.heard[0]) { all_said = true; speaker_said(); if (state == TALK_THINKING) fail("There was no answer."); }
}
static void sound(void)
{
    if (now.state != TALK_SPEAKING && now.state != TALK_THINKING) return; // the rest of an answer that was interrupted
    if (now.state == TALK_THINKING && !now.heard[0]) return;
    int n = opus_decode(dec, (uint8_t *)in, in_n, out, MOST, 0);
    if (n <= 0) { ESP_LOGW(TAG, "sound: %s", opus_strerror(n)); return; }
    out_n = n; out_at = 0;
    if (now.state == TALK_THINKING) go(TALK_SPEAKING);
}
static void pump(void)
{
    const int64_t t = esp_timer_get_time();
    const int state = now.state;
    grant();
    if (out_at < out_n) out_at += speaker_say(out + out_at, out_n - out_at);
    if (out_at < out_n) vTaskDelay(pdMS_TO_TICKS(20)); // there is plenty to play. What the server sends meanwhile waits in the network
    else {
        int r = receive(state == TALK_IDLE || state == TALK_FAILED ? 100 : 10);
        if (r == 1) message(); else if (r == 2) sound();
        if (r > 0) in_n = 0;
        if (r < 0) {
            if (state == TALK_SPEAKING && all_said) { hang_up(); return; } // it said goodbye
            if (state == TALK_IDLE || state == TALK_FAILED) hang_up(); else fail("The server hung up.");
            return;
        }
    }
    if (state == TALK_JOINING || state == TALK_LISTENING) hear();
    if (state == TALK_JOINING && t - since > 3 * SECOND) fail("The microphone didn\2t start.");
    if (state == TALK_LISTENING && t - since > 25 * SECOND && now.state == state) ask();
    if (state == TALK_THINKING && now.state == state && !now.heard[0] && t >= silence_at) silence();
    if (state == TALK_THINKING && now.state == state && t - since > (now.heard[0] ? 90 : 15) * SECOND) {
        const bool deaf = !now.heard[0];
        fail(deaf ? "I didn\2t catch that." : "The answer took too long.");
        if (deaf && kept_n) SET(now.replay = true);
    }
    if (state == TALK_IDLE && t - since > 100 * SECOND) hang_up();
}
static void replay(void) // plays on, a piece at a time
{
    if (out_at < out_n) out_at += speaker_say(out + out_at, out_n - out_at);
    if (out_at < out_n) return;
    if (kept_at + 2 > kept_n) { if (!all_said) { all_said = true; speaker_said(); } return; }
    const int n = kept[kept_at] << 8 | kept[kept_at + 1], got = opus_decode(dec, kept + kept_at + 2, n, out, MOST, 0);
    kept_at += 2 + n;
    out_at = 0; out_n = got > 0 ? got : 0;
}
static void do_(int what)
{
    const int state = now.state;
    if (what == ASK_START) { begin(); return; }
    if (what == ASK_SEND && state == TALK_LISTENING) { hear(); if (now.state == state) ask(); return; }
    if (what == ASK_REPLAY && now.replay && (state == TALK_IDLE || state == TALK_FAILED)) {
        quiet();
        hang_up();
        opus_decoder_ctl(dec, OPUS_RESET_STATE);
        all_said = false;
        speaker_wait();
        kept_at = 0;
        go(TALK_SPEAKING);
        return;
    }
    if (what != ASK_STOP && what != ASK_LEAVE) return;
    if (link_ && (state == TALK_SPEAKING || state == TALK_THINKING)) tell("{\"type\":\"abort\"}");
    quiet();
    xSemaphoreTake(lock, portMAX_DELAY);
    if (wish_state == WISH_NEW) { strcpy(granted, "Nothing was done, because the person stopped this."); wish_state = WISH_DONE; }
    xSemaphoreGive(lock);
    if (what == ASK_LEAVE || state == TALK_JOINING || state == TALK_LISTENING) hang_up(); // also makes the server forget a half question
    if (what == ASK_LEAVE) SET(now.replay = false);
    if (what == ASK_LEAVE || state != TALK_IDLE) go(TALK_IDLE);
}
static void task(void *arg)
{
    for (;;) {
        int what;
        if (xQueueReceive(box, &what, link_ || now.state == TALK_SPEAKING ? 0 : portMAX_DELAY)) do_(what);
        if (link_) pump(); else if (now.state == TALK_SPEAKING) { if (kept_at >= 0) replay(); vTaskDelay(pdMS_TO_TICKS(20)); }
        if (now.state == TALK_SPEAKING && all_said && out_at >= out_n && !speaker_saying()) go(TALK_IDLE);
    }
}
void talk_start(void *(*alloc)(size_t))
{
    uint8_t m[6];
    esp_read_mac(m, ESP_MAC_WIFI_STA); // as the server knows its devices
    snprintf(id, sizeof id, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    lock = xSemaphoreCreateMutex();
    enc = alloc(opus_encoder_get_size(1));
    dec = alloc(opus_decoder_get_size(1));
    in = alloc(PACKET); pcm = alloc(FRAME * 2); out = alloc(MOST * 2); kept = alloc(KEPT);
    QueueHandle_t q = xQueueCreate(8, sizeof(int));
    if (!lock || !q || !enc || !dec || !in || !pcm || !out || !kept || opus_encoder_init(enc, SOUND_HZ, 1, OPUS_APPLICATION_VOIP) || opus_decoder_init(dec, SOUND_HZ, 1)) { ESP_LOGE(TAG, "no room"); return; }
    opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(0));
    opus_encoder_ctl(enc, OPUS_SET_BITRATE(24000));
    opus_encoder_ctl(enc, OPUS_SET_MAX_BANDWIDTH(OPUS_BANDWIDTH_WIDEBAND)); // the server listens at 16 kHz
    opus_encoder_ctl(enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    box = q;
    // The stack is in PSRAM: this task never writes to flash. Above the drawing tasks, as a gap in speech is worse than a late frame
    if (xTaskCreatePinnedToCoreWithCaps(task, "talk", 40960, 0, 6, 0, 1, MALLOC_CAP_SPIRAM) != pdPASS) { ESP_LOGE(TAG, "no task"); box = 0; }
}
