// The sounds of the dice, made from scratch: every bounce is a short knock, mixed as it happens. Portable C.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SOUND_HZ 24000
typedef struct {
    float speed;  // how hard, in the units of dice.c: 1 is a touch, 20 a hard throw
    float after;  // seconds from now
    float pitch;  // 1 is a large die, more is smaller
    bool dice;    // against another die instead of the tray
} knock_t;
bool sound_init(void *(*alloc)(size_t));
void sound_knock(const knock_t *k);
bool sound_mix(int16_t *out, int n, float volume); // the next n samples; volume 0 to 1. False once everything is silent
