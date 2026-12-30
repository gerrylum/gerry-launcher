#include "clear.h"
#include <math.h>
#include <string.h>

// Noise: the sound is cut into overlapping pieces of 21 ms, and each piece into 257 pitches. Per pitch the strength of
// the noise is followed (Gerkmann and Hendriks, 2012: it is learned while there is probably no voice), and pitches
// that hold little else are turned down (Ephraim and Malah's decision-directed Wiener filter). Never to nothing, as
// that would warble.
#define HZ 24000
#define N 512
#define HALF (N / 2)
#define STEP CLEAR_STEP
#define BLOCK 480        // 20 ms for the level
#define LEAST .16f       // -16 dB, the most that noise is turned down
#define MOST 24.f        // the most that a quiet voice is turned up
#define TONE 7           // dB
#define TOP 16384.f      // half of full scale, where its loud moments end up
struct clear {
    float window[N], wave[HALF][2], turn[HALF / 2][2];  // tables: the shape of a piece, cos and sin
    float in[N], sum[N], z[HALF][2];
    float noise[HALF + 1], likely[HALF + 1], before[HALF + 1]; // before: the voice in the last piece
    float tone[HALF + 1];
    float hp[2];
    int pieces;
    float voiced;                                       // 0 to 1, how much of the last piece is voice
    float out[BLOCK], next[BLOCK], block[BLOCK];         // the level looks one block ahead
    int at;
    bool heard;
    float peak, want, gain, slope;
};
unsigned clear_size(void) { return sizeof(clear_t); }

/* ---------- pitches ---------- */
static void fft(clear_t *c) // of HALF complex numbers in z, in place
{
    float (*z)[2] = c->z;
    for (int i = 1, j = 0; i < HALF; i++) {
        int bit = HALF >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { const float a = z[i][0], b = z[i][1]; z[i][0] = z[j][0]; z[i][1] = z[j][1]; z[j][0] = a; z[j][1] = b; }
    }
    for (int len = 1; len < HALF; len *= 2)
        for (int k = 0; k < len; k++) {
            const float wr = c->turn[k * (HALF / 2 / len)][0], wi = c->turn[k * (HALF / 2 / len)][1];
            for (int i = k; i < HALF; i += 2 * len) {
                float *p = z[i], *q = z[i + len];
                const float r = q[0] * wr - q[1] * wi, m = q[0] * wi + q[1] * wr;
                q[0] = p[0] - r; q[1] = p[1] - m;
                p[0] += r; p[1] += m;
            }
        }
}
static float judge(clear_t *c, int k, float power) // how much of this pitch stays
{
    if (c->pieces < 6) c->noise[k] += (power - c->noise[k]) / (c->pieces + 1); // the first moment counts as noise. If it was not, that is soon forgotten
    float noise = c->noise[k] + 1e-3f;
    const float over = power / noise;
    float p = 1 / (1 + 32.6f * expf(-(over < 60 ? over : 60) * .969f)); // is this a voice, if voices are 15 dB above the noise?
    c->likely[k] += (p - c->likely[k]) * .05f;
    if (c->likely[k] > .99f && p > .99f) p = .99f; // else a noise that got louder would never be learned
    c->noise[k] += (1 - p) * (power - c->noise[k]) * .11f;
    noise = c->noise[k] + 1e-3f;
    const float now = power / noise - 1, snr = .95f * c->before[k] / noise + .05f * (now > 0 ? now : 0);
    float g = snr / (1 + snr);
    c->before[k] = g * g * power;
    return g < LEAST ? LEAST : g;
}
static void piece(clear_t *c)
{
    float (*z)[2] = c->z;
    for (int i = 0; i < HALF; i++) { z[i][0] = c->in[2 * i] * c->window[2 * i]; z[i][1] = c->in[2 * i + 1] * c->window[2 * i + 1]; }
    fft(c);
    float all = 0, kept = 0;
    // two real halves were transformed as one complex signal: take them apart, judge, and put them together for the way back
    for (int k = 0; k <= HALF / 2; k++) {
        const int m = (HALF - k) % HALF;
        const float er = (z[k][0] + z[m][0]) / 2, ei = (z[k][1] - z[m][1]) / 2, or = (z[k][1] + z[m][1]) / 2, oi = (z[m][0] - z[k][0]) / 2;
        const float wr = c->wave[k][0], wi = c->wave[k][1], tr = or * wr - oi * wi, ti = or * wi + oi * wr;
        float ar = er + tr, ai = ei + ti, br = er - tr, bi = -(ei - ti); // pitches k and HALF - k
        const float pa = ar * ar + ai * ai, pb = br * br + bi * bi, ga = judge(c, k, pa), gb = k == HALF / 2 ? ga : judge(c, HALF - k, pb);
        if (k > 3 && k < 85) { all += 1; kept += ga; } // 150 to 4000 Hz
        const float ta = ga * c->tone[k], tb = gb * c->tone[HALF - k];
        ar *= ta; ai *= ta; br *= tb; bi *= tb;
        const float Er = (ar + br) / 2, Ei = (ai - bi) / 2, Dr = (ar - br) / 2, Di = (ai + bi) / 2;
        const float Or = Dr * wr + Di * wi, Oi = Di * wr - Dr * wi;
        // conjugated, so that the same transform goes back
        z[k][0] = Er - Oi; z[k][1] = -(Ei + Or);
        if (k) { z[m][0] = Er + Oi; z[m][1] = -(Or - Ei); }
    }
    c->pieces++;
    c->voiced = (kept / all - LEAST) / (1 - LEAST);
    fft(c);
    for (int i = 0; i < HALF; i++) {
        c->sum[2 * i] += z[i][0] * c->window[2 * i] / HALF;
        c->sum[2 * i + 1] -= z[i][1] * c->window[2 * i + 1] / HALF;
    }
}

/* ---------- level ---------- */
static void block(clear_t *c) // a new block is there: how the gain moves during the one before it, which is played next
{
    float top = 0;
    for (int i = 0; i < BLOCK; i++) { const float v = fabsf(c->block[i]); if (v > top) top = v; }
    if (c->voiced > .12f) { // forgets a loud moment, but not in a pause: the room would swell up
        c->peak = c->heard ? c->peak * .992f : 0;
        c->heard = true;
    }
    if (top > c->peak) c->peak = top;
    const float most = c->heard ? MOST : 4, want = c->peak * most > TOP ? TOP / c->peak : most, both = want < c->want ? want : c->want;
    const float to = both < c->gain ? both : c->gain + (both - c->gain) * .08f; // up gently. Down before the loud moment comes
    c->slope = (to - c->gain) / BLOCK;
    c->want = want;
}

void clear_start(clear_t *c)
{
    memset(c, 0, sizeof *c);
    const float pi = 3.14159265f;
    for (int i = 0; i < N; i++) c->window[i] = sinf(pi * (i + .5f) / N) * .70710678f; // twice, and four pieces overlap: the sum is one
    for (int i = 0; i < HALF; i++) { c->wave[i][0] = cosf(2 * pi * i / N); c->wave[i][1] = -sinf(2 * pi * i / N); }
    for (int i = 0; i < HALF / 2; i++) { c->turn[i][0] = cosf(2 * pi * i / HALF); c->turn[i][1] = -sinf(2 * pi * i / HALF); }
    for (int k = 0; k <= HALF; k++) { // consonants live around 3 kHz, where this microphone in its case is weak
        const float x = log2f((k + .1f) * HZ / N / 3200.f) / .6f;
        c->tone[k] = powf(10, TONE * expf(-x * x) / 20);
    }
    c->want = c->gain = 1;
}
static float pass(float s[2], float x, const float b[3], const float a[2]) // one filter
{
    const float y = b[0] * x + s[0];
    s[0] = b[1] * x - a[0] * y + s[1];
    s[1] = b[2] * x - a[1] * y;
    return y;
}
static const float DEEP_B[3] = { 0.9816581f, -1.9633162f, 0.9816581f }, DEEP_A[2] = { -1.9629797f, 0.96365264f }; // from 100 Hz up
void clear_voice(clear_t *c, short *s, int n)
{
    for (; n >= STEP; n -= STEP, s += STEP) {
        memmove(c->in, c->in + STEP, sizeof c->in - STEP * sizeof *c->in);
        for (int i = 0; i < STEP; i++) c->in[N - STEP + i] = pass(c->hp, s[i], DEEP_B, DEEP_A);
        piece(c);
        for (int i = 0; i < STEP; i++) {
            const float v = c->out[c->at] * c->gain;
            c->gain += c->slope;
            s[i] = v > 32767 ? 32767 : v < -32767 ? -32767 : lrintf(v);
            c->block[c->at] = c->sum[i];
            if (++c->at == BLOCK) { block(c); memcpy(c->out, c->next, sizeof c->out); memcpy(c->next, c->block, sizeof c->next); c->at = 0; }
        }
        memmove(c->sum, c->sum + STEP, sizeof c->sum - STEP * sizeof *c->sum);
        memset(c->sum + N - STEP, 0, STEP * sizeof *c->sum);
    }
}

/* ---------- playing ---------- */
void clear_play(small_t *p, short *s, int n)
{
    static const float B[2][3] = { { 0.94948554f, -1.8989711f, 0.94948554f },    // from 280 Hz up
                                   { 1.1118208f, -1.0308824f, 0.34606705f } }, // 3 dB more around 3 kHz
                       A[2][2] = { { -1.8964178f, 0.90152438f }, { -1.0308824f, 0.45788785f } };
    for (int i = 0; i < n; i++) s[i] = clear_soft(pass(p->a[1], pass(p->a[0], s[i], B[0], A[0]), B[1], A[1]));
}
short clear_soft(float v)
{
    const float from = 24000, room = 8000, a = fabsf(v);
    if (a <= from) return v;
    const float t = (a - from) / room, y = from + room * t / (1 + t);
    return v < 0 ? -y : y;
}
