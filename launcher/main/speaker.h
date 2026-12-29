// The sound chip (ES8311), its amplifier, the speaker and the microphone. Everything is switched off while there is nothing to hear.
#pragma once
#include <stdbool.h>
#include "sound.h"
void speaker_init(void *(*alloc)(size_t));
void speaker_volume(float v);          // 0 to 1, 0 is off
void speaker_wake(void);               // sound will come soon: starting takes a moment
void speaker_knock(const knock_t *k);
void speaker_chime(bool on);           // one round of the timer's alarm, or silence it
// Speech, 16 bits at SOUND_HZ, from one task. None of these waits.
void speaker_listen(bool on);                // the microphone. The speaker is silent meanwhile
bool speaker_heard(int16_t *out, int n);     // the next n samples, false until there are that many
float speaker_loudness(void);                // at the microphone, 0 to 1
int speaker_say(const int16_t *s, int n);    // returns how many fitted
void speaker_said(void);                     // that was all of it
void speaker_hush(void);                     // stop at once and forget the rest
bool speaker_saying(void);                   // some of it is still to be heard
