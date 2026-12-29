// Finds values in a JSON text without taking memory. Portable C.
#include "json.h"
#include <stdlib.h>
#include <string.h>

const char *json_space(const char *p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; return p; }
static const char *skip_string(const char *p) // p at the opening quote, returns what follows the closing one
{
    for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
    return *p ? p + 1 : p;
}
static const char *skip(const char *p) // one value of any kind
{
    p = json_space(p);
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
const char *json_member(const char *o, const char *key) // value of a key in an object, or 0
{
    if (!o || *(o = json_space(o)) != '{') return 0;
    size_t n = strlen(key);
    for (o = json_space(o + 1); *o == '"';) {
        bool match = !strncmp(o + 1, key, n) && o[1 + n] == '"';
        o = json_space(skip_string(o));
        if (*o != ':') return 0;
        o = json_space(o + 1);
        if (match) return o;
        o = json_space(skip(o));
        if (*o != ',') return 0;
        o = json_space(o + 1);
    }
    return 0;
}
const char *json_element(const char *a, int i)
{
    if (!a || *(a = json_space(a)) != '[') return 0;
    a = json_space(a + 1);
    if (*a == ']') return 0;
    while (i-- > 0) { a = json_space(skip(a)); if (*a != ',') return 0; a = json_space(a + 1); }
    return *a ? a : 0;
}
bool json_number(const char *p, float *v)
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
bool json_string(const char *p, char *out, int size)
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
