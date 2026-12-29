// The sounds of the dice and the timer's alarm, made from scratch: every bounce is a short knock, mixed as it happens. Portable C.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "app.h" // knock_t

#define SOUND_HZ 24000
bool sound_init(void *(*alloc)(size_t));
void sound_knock(const knock_t *k);
void sound_chime(bool on);                         // one round of the alarm, 1.7 seconds, or silence it
bool sound_mix(int16_t *out, int n, float volume); // the next n samples; volume 0 to 1. False once everything is silent
