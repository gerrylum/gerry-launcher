// Reads what the voice server says. Portable C.
#include "talk.h"
#include "json.h"
#include "online.h"
#include <math.h>
#include <stdio.h>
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
/* the device tools */
static const char TOOLS[] = "{\"tools\":["
    "{\"name\":\"self.timer.start\",\"description\":\"Starts a countdown timer on the person's device. It runs there on its own, and its alarm rings there. Up to four can run at once.\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{"
    "\"hours\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":23},\"minutes\":{\"type\":\"integer\",\"minimum\":0},\"seconds\":{\"type\":\"integer\",\"minimum\":0},"
    "\"name\":{\"type\":\"string\",\"description\":\"What it is for, at most 14 letters, like Pasta. Only if the person said so.\"}},\"required\":[]}},"
    "{\"name\":\"self.timer.change\",\"description\":\"Pauses, resumes, cancels or adds time to a timer on the person's device.\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{"
    "\"action\":{\"type\":\"string\",\"enum\":[\"pause\",\"resume\",\"cancel\",\"add\"]},"
    "\"timer\":{\"type\":\"string\",\"description\":\"Its name, or its number in self.timer.list. Leave it out if there is only one. With cancel, 'all' is possible.\"},"
    "\"minutes\":{\"type\":\"integer\",\"minimum\":0,\"description\":\"Only for add\"},\"seconds\":{\"type\":\"integer\",\"minimum\":0,\"description\":\"Only for add\"}},\"required\":[\"action\"]}},"
    "{\"name\":\"self.timer.list\",\"description\":\"The timers on the person's device and the time each has left.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{},\"required\":[]}}"
    "]}";
static float amount(const char *args, const char *key, float most)
{
    float v = 0;
    char s[12];
    const char *p = json_member(args, key);
    if (!json_number(p, &v) && json_string(p, s, sizeof s)) json_number(s, &v); // some models write numbers as text
    return v > 0 ? v < most ? v : most : 0;
}
int talk_asked(const char *json, int *id, wish_t *w)
{
    char s[24];
    float n;
    if (!json_string(json_member(json, "type"), s, sizeof s) || strcmp(s, "mcp")) return ASKED_NOTHING;
    const char *p = json_member(json, "payload");
    if (!json_string(json_member(p, "method"), s, sizeof s) || !json_number(json_member(p, "id"), &n)) return ASKED_NOTHING; // without a number it is only news
    *id = (int)n;
    if (!strcmp(s, "initialize")) return ASKED_HELLO;
    if (!strcmp(s, "tools/list")) return ASKED_TOOLS;
    if (strcmp(s, "tools/call")) return ASKED_OTHER;
    p = json_member(p, "params");
    if (!json_string(json_member(p, "name"), s, sizeof s)) return ASKED_OTHER;
    const char *args = json_member(p, "arguments");
    *w = (wish_t){ 0 };
    if (!strcmp(s, "self.timer.start")) w->what = WISH_START;
    else if (!strcmp(s, "self.timer.change")) w->what = WISH_CHANGE;
    else if (!strcmp(s, "self.timer.list")) w->what = WISH_LIST;
    else return ASKED_OTHER;
    w->seconds = (int)(amount(args, "hours", 100) * 3600 + amount(args, "minutes", 6000) * 60 + amount(args, "seconds", 360000) + .5f);
    const char *name = json_member(args, w->what == WISH_START ? "name" : "timer");
    if (json_number(name, &n)) snprintf(w->timer, sizeof w->timer, "%d", (int)n); else words(name, w->timer, sizeof w->timer);
    json_string(json_member(args, "action"), w->action, sizeof w->action);
    return ASKED_WISH;
}
static int quoted(char *out, int size, const char *s) // as it has to be inside a JSON text
{
    int n = 0;
    for (; *s && n < size - 3; s++) {
        const unsigned char c = *s;
        if (c == '"' || c == '\\') out[n++] = '\\';
        out[n++] = c == 2 ? '\'' : c < 32 ? ' ' : c;
    }
    out[n] = 0;
    return n;
}
int talk_reply(char *out, size_t size, const char *session, int asked, int id, const char *text)
{
    char q[WISH_ANSWER + 60];
    if (asked == ASKED_NOTHING) return 0;
    int n = snprintf(out, size, "{\"session_id\":\"%s\",\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"id\":%d,", session, id);
    if (n >= (int)size) return 0;
    char *o = out + n;
    const int left = (int)size - n;
    int k;
    if (asked == ASKED_TOOLS) k = snprintf(o, left, "\"result\":%s}}", TOOLS);
    else if (asked == ASKED_OTHER) k = snprintf(o, left, "\"error\":{\"code\":-32601,\"message\":\"This device does not have that\"}}}");
    else {
        quoted(q, sizeof q, text);
        if (asked == ASKED_HELLO) k = snprintf(o, left, "\"result\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"glass-launcher\",\"version\":\"%s\"}}}}", q);
        else k = snprintf(o, left, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"%s\"}],\"isError\":false}}}", q);
    }
    return k < left ? n + k : 0;
}
bool talk_place(const char *json, char *url, size_t nurl, char *token, size_t ntoken)
{
    const char *w = json_member(json, "websocket");
    json_string(json_member(w, "token"), token, ntoken);
    if (strpbrk(token, "\r\n")) token[0] = 0; // goes into a header
    return json_string(json_member(w, "url"), url, nurl) && (!strncmp(url, "ws://", 5) || !strncmp(url, "wss://", 6)) && !strpbrk(url, "\r\n ");
}
#define PIECE 480 // 20 ms
static void louder(louder_t *l, short *s, int n, float keeps, float most, float up)
{
    for (int at = 0; at < n; at += PIECE) {
        const int m = n - at < PIECE ? n - at : PIECE;
        float top = 0;
        for (int i = 0; i < m; i++) { float v = s[at + i] < 0 ? -(float)s[at + i] : s[at + i]; if (v > top) top = v; }
        l->peak = top > l->peak * keeps ? top : l->peak * keeps; // forgets a loud moment within seconds
        float want = l->peak * most > 16384 ? 16384 / l->peak : most; // half of full scale
        const float from = l->gain, to = want < from ? want : from + (want - from) * up; // down at once, up gently
        for (int i = 0; i < m; i++) { float v = s[at + i] * (from + (to - from) * i / m); s[at + i] = v > 32767 ? 32767 : v < -32767 ? -32767 : (short)v; }
        l->gain = to;
    }
}
void talk_louder(louder_t *l, short *s, int n) { louder(l, s, n, .995f, 40, .15f); }
void talk_even(louder_t *l, short *s, int n) { louder(l, s, n, .998f, 24, .06f); } // slower, so that the room does not swell up in every pause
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
