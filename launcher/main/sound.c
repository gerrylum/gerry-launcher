#include "sound.h"
#include <math.h>
#include <string.h>

#define KINDS 4                         // versions of each knock, so no two in a row are the same
#define LONG (SOUND_HZ * 90 / 1000)
#define VOICES 10
static int16_t *made[2][KINDS];
typedef struct { const int16_t *s; int wait; float at, step, gain, soft, low; } voice_t;
static voice_t voice[VOICES];
static uint32_t seed = 77;
static float rnd01(void) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.f; }

// A struck object rings at a few pitches at once, each fading at its own pace. Pitch, strength, fading time in ms:
typedef struct { float hz, gain, ms; } ring_t;
static const ring_t RINGS[2][7] = {
    { { 560, .30f, 15 }, { 930, .50f, 12 }, { 1480, .80f, 10 }, { 2350, .75f, 7 }, { 3700, .55f, 4.5f }, { 5400, .35f, 3 }, { 7600, .18f, 2 } }, // a die on a wooden tray
    { { 1250, .25f, 8 }, { 2650, .70f, 7 }, { 3900, .85f, 5.5f }, { 5250, .70f, 4 }, { 6900, .50f, 3 }, { 8800, .30f, 2 }, { 10400, .15f, 1.5f } }, // two dice
};
static void make(int16_t *o, float *t, const ring_t *r, float hiss)
{
    float phase[7], turn[7], gain[7], fade[7], top = 0, low = 0;
    for (int i = 0; i < 7; i++) {
        turn[i] = 2 * 3.14159265f * r[i].hz * (.88f + rnd01() * .24f) / SOUND_HZ;
        gain[i] = r[i].gain * (.7f + rnd01() * .6f);
        fade[i] = expf(-1000.f / (r[i].ms * SOUND_HZ));
        phase[i] = 0;
    }
    float h = hiss, hf = expf(-1000.f / (1.1f * SOUND_HZ));
    for (int n = 0; n < LONG; n++) {
        float v = 0;
        for (int i = 0; i < 7; i++) { v += gain[i] * sinf(phase[i]); phase[i] += turn[i]; if (phase[i] > 6.2831853f) phase[i] -= 6.2831853f; gain[i] *= fade[i]; }
        low += (rnd01() * 2 - 1 - low) * .6f; // the scratch of the first moment
        v += low * h; h *= hf;
        v *= n < LONG - 240 ? 1 : (LONG - n) / 240.f;
        t[n] = v;
        if (fabsf(v) > top) top = fabsf(v);
    }
    for (int n = 0; n < LONG; n++) o[n] = t[n] / top * 32000;
}
bool sound_init(void *(*alloc)(size_t))
{
    int16_t *p = alloc(2 * KINDS * (LONG + 2) * sizeof *p);
    float *t = alloc(LONG * sizeof *t); // only used here
    if (!p || !t) return false;
    for (int d = 0; d < 2; d++) for (int k = 0; k < KINDS; k++, p += LONG + 2) { made[d][k] = p; make(p, t, RINGS[d], d ? .9f : .7f); p[LONG] = p[LONG + 1] = 0; }
    return true;
}
void sound_knock(const knock_t *k)
{
    static int last;
    float g = k->speed / 22;
    if (!made[0][0] || g < .02f) return;
    g = g > 1 ? 1 : g;
    voice_t *v = voice;
    for (int i = 0; i < VOICES; i++) { // a free place, else the quietest one
        if (!voice[i].s) { v = &voice[i]; break; }
        if (voice[i].gain * (LONG - voice[i].at) < v->gain * (LONG - v->at)) v = &voice[i];
    }
    float gain = powf(g, 1.15f) * (k->dice ? .75f : 1);
    if (v->s && v->gain * (LONG - v->at) > gain * LONG) return;
    last = (last + 1 + (int)(rnd01() * (KINDS - 1))) % KINDS;
    *v = (voice_t){ .s = made[k->dice][last], .wait = k->after * SOUND_HZ, .step = k->pitch * (.95f + rnd01() * .1f), .gain = gain, .soft = .35f + .65f * sqrtf(g) }; // a gentle knock is duller too
}
// The alarm: three rising notes, twice. Each is a pure tone with a short overtone, as of a bar that is struck.
typedef struct { float now, last, a, b; int wait, left; } bar_t;
static bar_t bar[12];
void sound_chime(bool on)
{
    if (!on) { // fades within some milliseconds, as cutting it off would click
        for (int i = 0; i < 12; i++) { bar[i].a *= .985f; bar[i].b *= .985f * .985f; if (bar[i].wait > 0) bar[i].left = 0; else if (bar[i].left > 1200) bar[i].left = 1200; }
        return;
    }
    static const float NOTE[3] = { 1318.5f, 1661.2f, 1975.5f };
    for (int i = 0; i < 12; i++) {
        const int k = i / 2, over = i % 2; // 6 strokes
        const float w = 2 * 3.14159265f * NOTE[k % 3] * (over ? 3.93f : 1) / SOUND_HZ, r = expf(-1000.f / ((over ? 28 : k % 3 == 2 ? 190 : 110) * (float)SOUND_HZ));
        bar[i] = (bar_t){ .now = 0, .last = -(over ? 5000 : 21000) * sinf(w) / r, .a = 2 * r * cosf(w), .b = r * r, .wait = (k % 3 * .13f + k / 3 * .62f) * SOUND_HZ, .left = SOUND_HZ * (over ? .2f : .85f) };
    }
}
bool sound_mix(int16_t *out, int n, float volume)
{
    static float sum[256];
    bool any = false;
    if (n > 256) n = 256;
    memset(sum, 0, n * sizeof *sum);
    for (voice_t *v = voice; v < voice + VOICES; v++) {
        if (!v->s) continue;
        any = true;
        int i = 0;
        if (v->wait >= n) { v->wait -= n; continue; }
        i = v->wait; v->wait = 0;
        for (; i < n; i++) {
            int a = v->at;
            if (a >= LONG) { v->s = 0; break; }
            float f = v->at - a, s = v->s[a] + (v->s[a + 1] - v->s[a]) * f;
            v->low += (s - v->low) * v->soft;
            sum[i] += v->low * v->gain;
            v->at += v->step;
        }
    }
    for (bar_t *b = bar; b < bar + 12; b++) {
        if (b->left <= 0) continue;
        any = true;
        if (b->wait >= n) { b->wait -= n; continue; }
        for (int i = b->wait; i < n; i++) { float v = b->a * b->now - b->b * b->last; b->last = b->now; b->now = v; sum[i] += v; }
        b->left -= n - b->wait;
        b->wait = 0;
    }
    float g = volume * volume * 1.7f / 32768;
    for (int i = 0; i < n; i++) { // loud moments bend softly instead of breaking
        float x = sum[i] * g;
        x = x > 1.5f ? 1 : x < -1.5f ? -1 : x - x * x * x * (4 / 27.f);
        out[i] = x * 32000;
    }
    return any;
}
