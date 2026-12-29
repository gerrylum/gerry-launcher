// Reads what the voice server says. Portable C.
#include "talk.h"
#include "json.h"
#include "online.h"
#include <math.h>
#include <string.h>

static void no_pictures(char *s) // the font has no emoji, and a row of question marks would be worse than nothing
{
    char *o = s;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        int n = *p >= 0xF0 ? 4 : *p >= 0xE0 ? 3 : *p >= 0xC0 ? 2 : 1, k = 0;
        bool drop = n == 4 || (n == 3 && ((p[0] == 0xE2 && p[1] >= 0x86 && p[1] <= 0xAF) || (p[0] == 0xE2 && p[1] == 0x80 && p[2] == 0x8D) || (p[0] == 0xEF && p[1] == 0xB8)));
        for (; k < n && *p; k++, p++) if (!drop) *o++ = *p;
    }
    *o = 0;
}
static void words(const char *value, char *text, size_t size)
{
    char s[600];
    json_string(value, s, sizeof s);
    no_pictures(s);
    const char *p = s;
    while (*p == ' ' || *p == '\n') p++;
    plain_text(text, p, size);
    for (size_t n = strlen(text); n && text[n - 1] == ' ';) text[--n] = 0;
}
int talk_message(const char *json, char *text, size_t size)
{
    char type[12], state[20];
    text[0] = 0;
    json_string(json_member(json, "type"), type, sizeof type);
    json_string(json_member(json, "state"), state, sizeof state);
    if (!strcmp(type, "hello")) { json_string(json_member(json, "session_id"), text, size); return HEARD_HELLO; }
    if (!strcmp(type, "stt")) { words(json_member(json, "text"), text, size); return HEARD_QUESTION; }
    if (strcmp(type, "tts")) return HEARD_NOTHING;
    if (!strcmp(state, "start")) return HEARD_START;
    if (!strcmp(state, "stop")) return HEARD_STOP;
    if (strcmp(state, "sentence_start")) return HEARD_NOTHING;
    words(json_member(json, "text"), text, size);
    return HEARD_SENTENCE;
}
bool talk_place(const char *json, char *url, size_t nurl, char *token, size_t ntoken)
{
    const char *w = json_member(json, "websocket");
    json_string(json_member(w, "token"), token, ntoken);
    if (strpbrk(token, "\r\n")) token[0] = 0; // goes into a header
    return json_string(json_member(w, "url"), url, nurl) && (!strncmp(url, "ws://", 5) || !strncmp(url, "wss://", 6)) && !strpbrk(url, "\r\n ");
}
#define PIECE 480 // 20 ms
void talk_louder(louder_t *l, short *s, int n)
{
    for (int at = 0; at < n; at += PIECE) {
        const int m = n - at < PIECE ? n - at : PIECE;
        float top = 0;
        for (int i = 0; i < m; i++) { float v = s[at + i] < 0 ? -(float)s[at + i] : s[at + i]; if (v > top) top = v; }
        l->peak = top > l->peak * .995f ? top : l->peak * .995f; // forgets a loud moment within seconds
        float want = l->peak > 410 ? 16384 / l->peak : 40;       // half of full scale, at most 40 times louder
        const float from = l->gain, to = want < from ? want : from + (want - from) * .15f; // down at once, up gently
        for (int i = 0; i < m; i++) { float v = s[at + i] * (from + (to - from) * i / m); s[at + i] = v > 32767 ? 32767 : v < -32767 ? -32767 : (short)v; }
        l->gain = to;
    }
}
int talk_ear(ear_t *e, const short *s, int n)
{
    float sum = 0;
    for (int i = 0; i < n; i++) sum += (float)s[i] * s[i];
    const float v = sqrtf(sum / n) + 1;
    if (!e->n) e->lowest = e->before = v;
    if (++e->n % 40 == 0) { e->before = e->lowest; e->lowest = v; } // the quietest moment of the last seconds is the room
    if (v < e->lowest) e->lowest = v;
    const float room = e->lowest < e->before ? e->lowest : e->before;
    if (v > 2.5f * room && v > 6) { if (e->voiced < 4) e->voiced++; e->quiet = 0; return EAR_VOICE; }
    e->quiet++;
    if (e->voiced < 4 && e->quiet > 10) e->voiced = 0; // it was only a knock
    return e->voiced >= 4 && e->quiet >= 20 ? EAR_DONE : e->quiet > 8 ? EAR_LONG_PAUSE : EAR_PAUSE;
}
