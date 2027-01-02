#include "sounds.h"
#include "game.h"
static void (*out)(const knock_t *k);
static float due, gust, duck; // duck: the engine steps back for a moment, so that the rest is heard
static uint32_t seed = 5;
static float rnd(void) { seed = seed * 1664525 + 1013904223; return (seed >> 8) / 16777216.f; }
static void one(float speed, float after, float pitch, bool sharp) { const knock_t k = { speed, after, pitch, sharp }; out(&k); }
static void glide(int n, float speed, float from, float to, float gap, bool sharp) { for (int i = 0; i < n; i++) one(speed, i * gap, from + (to - from) * i / (n - 1), sharp); }
static void bell(float speed, float after, float pitch) { one(speed, after, pitch, false); one(speed * .7f, after, pitch * .84f, true); }
void sounds_start(void (*knock)(const knock_t *k)) { out = knock; }

// Each ship has its own: how deep, and how many beats a second. A better engine beats faster
void sounds_engine(int ship, int level, float power, float loud, float dt)
{
    static const struct { float pitch, beats, loud; } E[SHIPS] = { [SPARROW] = { .25f, 22, .95f }, [DART] = { .38f, 30, .75f }, [MULE] = { .16f, 16, 1.15f }, [WARDEN] = { .2f, 24, 1.05f }, [NOVA] = { .31f, 33, .75f } };
    if (!out) return;
    if (power > 2.5f) power = 2.5f;
    const float gap = 1 / (E[ship].beats * (1 + .07f * level) * (.55f + .45f * power));
    due -= dt; duck -= dt;
    if (duck > 0) loud *= .4f;
    if (due < -.1f) due = 0; // it was off for a while
    for (int n = 0; due < .05f && n < 5; n++) { // a little ahead, so that a slow picture leaves no hole
        one(4.6f * E[ship].loud * loud * (.6f + .4f * power) * (.85f + .3f * rnd()), due > 0 ? due : 0, E[ship].pitch * (.7f + .3f * power), false);
        due += gap;
    }
}
void sounds_wind(float s, float dt)
{
    gust -= dt;
    if (!out || s < .1f || gust > 0) return;
    gust = .09f + .1f * rnd();
    one(2 + 4 * s * rnd(), 0, .5f + .5f * rnd(), false);
}
void hear(int what)
{
    if (!out) return;
    if (what != HEAR_PASS) duck = .22f;
    switch (what) {
    case HEAR_SHOT: glide(5, 9, 4.2f, 1.6f, .013f, false); duck = .08f; break;
    case HEAR_THEIRS: glide(5, 10, 1.8f, .7f, .02f, false); duck = .1f; break;
    case HEAR_HIT: one(22, 0, .5f, false); one(20, .01f, .7f, true); one(16, .05f, .3f, false); break;
    case HEAR_BOOM: one(22, 0, .5f, true); for (int i = 0; i < 6; i++) one(22 - i * 2.3f, .03f + i * .09f, .36f - i * .035f, false); duck = .8f; break;
    case HEAR_CATCH: bell(14, 0, 1.6f); bell(16, .07f, 2.4f); break;
    case HEAR_GATE: bell(14, 0, 1.2f); bell(17, .08f, 1.8f); break;
    case HEAR_RING: bell(16, 0, 1.5f); break;
    case HEAR_MISS: one(14, 0, .6f, false); one(14, .1f, .42f, false); break;
    case HEAR_PASS: for (int i = 0; i < 5; i++) one((float[]){ 4, 7, 10, 7, 4 }[i], i * .032f, .8f - i * .08f, false); break;
    case HEAR_ALARM: bell(15, 0, .9f); bell(15, .14f, .68f); break;
    case HEAR_JUMP: one(22, 0, .2f, false); one(18, .02f, .45f, false); glide(7, 15, .5f, 2.6f, .05f, false); break;
    case HEAR_DOCKED: one(20, 0, .4f, false); one(17, .16f, .7f, true); bell(14, .32f, 1.2f); break;
    case HEAR_COIN: bell(13, 0, 2.2f); bell(12, .06f, 3); break;
    case HEAR_WIN: for (int i = 0; i < 6; i++) bell(16, i * .09f, (float[]){ 1, 1.26f, 1.5f, 2, 1.5f, 2 }[i]); duck = .6f; break;
    case HEAR_LOSE: one(15, 0, .75f, false); one(15, .15f, .5f, false); break;
    case HEAR_ROLL: for (int i = 0; i < 9; i++) one(16 - i * 1.2f, i * .045f + i * i * .007f + rnd() * .02f, .9f + .4f * rnd(), i & 1); break;
    case HEAR_STOP: one(14, 0, 1.1f, false); break;
    }
}
