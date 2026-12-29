// Reads the small part of Open-Meteo's answers that the launcher needs. Portable C.
#include "online.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *space(const char *p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; return p; }
static const char *skip_string(const char *p) // p at the opening quote, returns what follows the closing one
{
    for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
    return *p ? p + 1 : p;
}
static const char *skip(const char *p) // one value of any kind
{
    p = space(p);
    if (*p == '"') return skip_string(p);
    if (*p != '{' && *p != '[') { while (*p && !strchr(",]} \n\r\t", *p)) p++; return p; }
    int deep = 0;
    while (*p) {
        if (*p == '"') { p = skip_string(p); continue; }
        if (*p == '{' || *p == '[') deep++;
        if ((*p == '}' || *p == ']') && --deep == 0) return p + 1;
        p++;
    }
    return p;
}
static const char *member(const char *o, const char *key) // value of a key in an object, or 0
{
    if (!o || *(o = space(o)) != '{') return 0;
    size_t n = strlen(key);
    for (o = space(o + 1); *o == '"';) {
        bool match = !strncmp(o + 1, key, n) && o[1 + n] == '"';
        o = space(skip_string(o));
        if (*o != ':') return 0;
        o = space(o + 1);
        if (match) return o;
        o = space(skip(o));
        if (*o != ',') return 0;
        o = space(o + 1);
    }
    return 0;
}
static const char *element(const char *a, int i)
{
    if (!a || *(a = space(a)) != '[') return 0;
    a = space(a + 1);
    if (*a == ']') return 0;
    while (i-- > 0) { a = space(skip(a)); if (*a != ',') return 0; a = space(a + 1); }
    return *a ? a : 0;
}
static bool number(const char *p, float *v)
{
    if (!p || !((*p >= '0' && *p <= '9') || *p == '-')) return false;
    *v = strtof(p, 0);
    return true;
}
static void utf8(char *out, int size, int *n, unsigned c)
{
    int k = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    if (*n + k >= size) return;
    if (k == 1) out[(*n)++] = c;
    else { out[(*n)++] = (0xF00 >> k & 0xFF) | c >> 6 * (k - 1); while (--k) out[(*n)++] = 0x80 | (c >> 6 * (k - 1) & 63); }
}
static bool string(const char *p, char *out, int size)
{
    out[0] = 0;
    if (!p || *p != '"') return false;
    int n = 0;
    for (p++; *p && *p != '"'; p++) {
        if (*p != '\\') { if (n < size - 1) out[n++] = *p; continue; }
        if (!*++p) break;
        if (*p != 'u') { utf8(out, size, &n, *p == 'n' || *p == 't' || *p == 'r' ? ' ' : (unsigned char)*p); continue; }
        char h[5] = { 0 };
        for (int i = 0; i < 4 && p[1]; i++) h[i] = *++p;
        unsigned c = strtoul(h, 0, 16);
        if (c >= 0xD800 && c < 0xDC00 && p[1] == '\\' && p[2] == 'u') {
            p += 2;
            for (int i = 0; i < 4 && p[1]; i++) h[i] = *++p;
            c = 0x10000 + ((c - 0xD800) << 10) + ((strtoul(h, 0, 16) - 0xDC00) & 0x3FF);
        }
        utf8(out, size, &n, c);
    }
    out[n] = 0;
    return n > 0;
}
void plain_text(char *out, const char *s, int size)
{
    static const char LATIN[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"               // U+00C0
        "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs"; // U+0100
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && n < size - 1;) {
        unsigned c = *p++;
        if (c >= 0x80) {
            int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            c &= 0x3F >> k;
            while (k-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 63);
            c = c >= 0xC0 && c < 0xC0 + sizeof LATIN - 1 ? LATIN[c - 0xC0] : c == 0x2019 || c == 0x2018 ? '\'' : c == 0xA0 ? ' ' : c == 0x2013 ? '-' : '?';
        }
        out[n++] = c < 32 ? ' ' : c == 127 ? '?' : c;
    }
    out[n] = 0;
}
void url_text(char *out, const char *s, int size)
{
    int n = 0;
    for (; *s && n + 4 < size; s++) {
        unsigned char c = *s;
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) out[n++] = c;
        else n += snprintf(out + n, size - n, "%%%02X", c);
    }
    out[n] = 0;
}

bool read_weather(const char *j, weather_t *w, int *utc_offset)
{
    const char *now = member(j, "current"), *hours = member(j, "hourly"), *days = member(j, "daily");
    const char *time = member(hours, "time"), *temp = member(hours, "temperature_2m");
    float code, day = 1, off;
    weather_t r = { 0 };
    if (!number(member(now, "temperature_2m"), &r.temp) || !number(member(now, "weather_code"), &code) || !number(member(j, "utc_offset_seconds"), &off)) return false;
    number(member(now, "is_day"), &day);
    number(member(now, "wind_speed_10m"), &r.wind);
    if (!number(element(member(days, "temperature_2m_max"), 0), &r.high)) r.high = r.temp;
    if (!number(element(member(days, "temperature_2m_min"), 0), &r.low)) r.low = r.temp;
    if (r.temp > r.high) r.high = r.temp; // the day's forecast may lag behind
    if (r.temp < r.low) r.low = r.temp;
    r.code = code; r.day = day > 0;
    for (int i = 0; i < HOURS; i++) {
        char t[20];
        float v;
        const char *c;
        if (!string(element(time, i), t, sizeof t) || strlen(t) < 13 || !(c = strchr(t, 'T')) || !number(element(temp, i), &v)) break;
        r.hour[i] = atoi(c + 1);
        r.tenths[i] = (int)(v * 10 + (v < 0 ? -.5f : .5f));
        r.hours = i + 1;
    }
    *w = r;
    *utc_offset = (int)off;
    return true;
}
int read_towns(const char *j, town_t *out, int max)
{
    if (*space(j) != '{' || member(j, "error")) return -1;
    const char *list = member(j, "results"), *o;
    int n = 0;
    for (int i = 0; n < max && (o = element(list, i)); i++) {
        char s[96], land[18], code[4];
        town_t t = { 0 };
        if (string(member(o, "feature_code"), s, sizeof s) && strncmp(s, "PPL", 3)) continue; // not a park or an airport
        if (!string(member(o, "name"), s, sizeof s) || !number(member(o, "latitude"), &t.lat) || !number(member(o, "longitude"), &t.lon)) continue;
        plain_text(t.name, s, sizeof t.name);
        string(member(o, "country_code"), code, sizeof code);
        if (!string(member(o, "country"), s, sizeof s)) strcpy(s, code);
        plain_text(land, strlen(s) > 16 ? code : s, sizeof land);
        t.fahrenheit = !strcmp(code, "US") || !strcmp(code, "LR") || !strcmp(code, "KY") || !strcmp(code, "BS") || !strcmp(code, "BZ") || !strcmp(code, "PW");
        string(member(o, "admin1"), s, sizeof s);
        char area[96];
        plain_text(area, s, 60);
        int k = sizeof t.area - 3 - (int)strlen(land);
        if (area[0] && land[0]) snprintf(t.area, sizeof t.area, "%.*s, %s", k, area, land);
        else snprintf(t.area, sizeof t.area, "%.35s", area[0] ? area : land);
        out[n++] = t;
    }
    return n;
}
