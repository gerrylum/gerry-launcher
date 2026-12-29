// The sound chip (ES8311), its amplifier and the speaker. Everything is switched off while there is nothing to hear.
#pragma once
#include <stdbool.h>
#include "sound.h"
void speaker_init(void *(*alloc)(size_t));
void speaker_volume(float v);          // 0 to 1, 0 is off
void speaker_wake(void);               // sound will come soon: starting takes a moment
void speaker_knock(const knock_t *k);
