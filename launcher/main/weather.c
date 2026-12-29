// Reads the small part of Open-Meteo's answers that the launcher needs. Portable C.
#include "online.h"
#include "json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
            c = c >= 0xC0 && c < 0xC0 + sizeof LATIN - 1 ? LATIN[c - 0xC0] : c == 0x2019 || c == 0x2018 ? '\'' : c == 0x201C || c == 0x201D ? '"' : c == 0xA0 || c == 0x202F ? ' ' : c >= 0x2010 && c <= 0x2015 ? '-' : c == 0x2026 ? '.' : c == 0xB0 ? 1 : '?';
        }
        out[n++] = c == 1 ? 1 : c < 32 ? ' ' : c == 127 ? '?' : c; // 1 is the degree sign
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
    const char *now = json_member(j, "current"), *hours = json_member(j, "hourly"), *days = json_member(j, "daily");
    const char *time = json_member(hours, "time"), *temp = json_member(hours, "temperature_2m");
    float code, day = 1, off;
    weather_t r = { 0 };
    if (!json_number(json_member(now, "temperature_2m"), &r.temp) || !json_number(json_member(now, "weather_code"), &code) || !json_number(json_member(j, "utc_offset_seconds"), &off)) return false;
    json_number(json_member(now, "is_day"), &day);
    json_number(json_member(now, "wind_speed_10m"), &r.wind);
    if (!json_number(json_element(json_member(days, "temperature_2m_max"), 0), &r.high)) r.high = r.temp;
    if (!json_number(json_element(json_member(days, "temperature_2m_min"), 0), &r.low)) r.low = r.temp;
    if (r.temp > r.high) r.high = r.temp; // the day's forecast may lag behind
    if (r.temp < r.low) r.low = r.temp;
    r.code = code; r.day = day > 0;
    for (int i = 0; i < HOURS; i++) {
        char t[20];
        float v;
        const char *c;
        if (!json_string(json_element(time, i), t, sizeof t) || strlen(t) < 13 || !(c = strchr(t, 'T')) || !json_number(json_element(temp, i), &v)) break;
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
    if (*json_space(j) != '{' || json_member(j, "error")) return -1;
    const char *list = json_member(j, "results"), *o;
    int n = 0;
    for (int i = 0; n < max && (o = json_element(list, i)); i++) {
        char s[96], land[18], code[4];
        town_t t = { 0 };
        if (json_string(json_member(o, "feature_code"), s, sizeof s) && strncmp(s, "PPL", 3)) continue; // not a park or an airport
        if (!json_string(json_member(o, "name"), s, sizeof s) || !json_number(json_member(o, "latitude"), &t.lat) || !json_number(json_member(o, "longitude"), &t.lon)) continue;
        plain_text(t.name, s, sizeof t.name);
        json_string(json_member(o, "country_code"), code, sizeof code);
        if (!json_string(json_member(o, "country"), s, sizeof s)) strcpy(s, code);
        plain_text(land, strlen(s) > 16 ? code : s, sizeof land);
        t.fahrenheit = !strcmp(code, "US") || !strcmp(code, "LR") || !strcmp(code, "KY") || !strcmp(code, "BS") || !strcmp(code, "BZ") || !strcmp(code, "PW");
        json_string(json_member(o, "admin1"), s, sizeof s);
        char area[96];
        plain_text(area, s, 60);
        int k = sizeof t.area - 3 - (int)strlen(land);
        if (area[0] && land[0]) snprintf(t.area, sizeof t.area, "%.*s, %s", k, area, land);
        else snprintf(t.area, sizeof t.area, "%.35s", area[0] ? area : land);
        out[n++] = t;
    }
    return n;
}
