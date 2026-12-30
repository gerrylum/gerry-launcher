// The recorder's files: ordinary WAV files, so that every computer plays them.
#include "tape.h"
#include <stdio.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = v >> i * 8; }
static uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t get16(const uint8_t *p) { return p[0] | p[1] << 8; }

void tape_head(uint8_t h[TAPE_HEAD], uint32_t bytes)
{
    memset(h, 0, TAPE_HEAD);
    memcpy(h, "RIFF", 4); put32(h + 4, bytes ? bytes + TAPE_HEAD - 8 : 0xFFFFFFFF);
    memcpy(h + 8, "WAVEfmt ", 8); put32(h + 16, 16);
    h[20] = 1; h[22] = 1;                                       // plain samples, one channel
    put32(h + 24, TAPE_HZ); put32(h + 28, TAPE_HZ * 2); h[32] = 2; h[34] = 16;
    memcpy(h + 36, "JUNK", 4); put32(h + 40, TAPE_HEAD - 52);   // fills the sector, players skip it
    memcpy(h + TAPE_HEAD - 8, "data", 4); put32(h + TAPE_HEAD - 4, bytes ? bytes : 0xFFFFFFFF);
}
bool tape_check(const uint8_t *h, size_t n, uint32_t size, uint32_t *from, uint32_t *bytes, bool *whole)
{
    bool ours = false;
    if (n < 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
    for (size_t at = 12; at + 8 <= n;) {
        const uint32_t k = get32(h + at + 4);
        if (!memcmp(h + at, "data", 4)) {
            const uint32_t there = size > at + 8 ? size - at - 8 : 0;
            *from = at + 8;
            *bytes = (k < there ? k : there) & ~1u;
            *whole = k <= there;
            return ours;
        }
        if (!memcmp(h + at, "fmt ", 4)) {
            if (k < 16 || at + 24 > n) return false;
            ours = get16(h + at + 8) == 1 && get16(h + at + 10) == 1 && get32(h + at + 12) == TAPE_HZ && get16(h + at + 22) == 16;
        }
        if (k > n) return false;
        at += 8 + k + (k & 1);
    }
    return false;
}
void tape_name(char out[TAPE_NAME], int y, int m, int d, int h, int min, int s) { snprintf(out, TAPE_NAME, "%04d-%02d-%02d %02d-%02d-%02d.wav", y, m, d, h, min, s); }
bool tape_when(const char *f, int w[6])
{
    static const char SHAPE[] = "0000-00-00 00-00-00.";
    for (int i = 0; SHAPE[i]; i++) if (SHAPE[i] == '0' ? f[i] < '0' || f[i] > '9' : f[i] != SHAPE[i]) return false;
    if (sscanf(f, "%4d-%2d-%2d %2d-%2d-%2d", w, w + 1, w + 2, w + 3, w + 4, w + 5) != 6 || strchr(f, '.') != f + 19) return false;
    return w[1] >= 1 && w[1] <= 12 && w[2] >= 1 && w[2] <= 31 && w[3] < 24 && w[4] < 60 && w[5] < 60;
}
static bool before(const char *a, const char *b) // the newest first, then those with a name, by it
{
    int w[6];
    const bool x = tape_when(a, w), y = tape_when(b, w);
    return x != y ? x : x ? strcmp(a, b) > 0 : strcmp(a, b) < 0;
}
int tape_enlist(tapes_t *t, const char *file, int ms)
{
    int i = 0;
    while (i < t->n && before(t->t[i].file, file)) i++;
    if (i < t->n && !strcmp(t->t[i].file, file)) { t->t[i].ms = ms; return i; }
    if (t->n == TAPES) { t->more++; if (i == TAPES) return -1; } else t->n++;
    memmove(&t->t[i + 1], &t->t[i], (t->n - 1 - i) * sizeof t->t[0]);
    snprintf(t->t[i].file, TAPE_NAME, "%s", file);
    t->t[i].ms = ms;
    return i;
}
void tape_remove(tapes_t *t, const char *file)
{
    for (int i = 0; i < t->n; i++) if (!strcmp(t->t[i].file, file)) { t->n--; memmove(&t->t[i], &t->t[i + 1], (t->n - i) * sizeof t->t[0]); return; }
}
