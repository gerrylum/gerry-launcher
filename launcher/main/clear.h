#pragma once
// Makes recorded speech clearer. Portable C, tested on a PC. See clear.c.
#include <stdbool.h>
#define CLEAR_STEP 128 // samples that go through at a time
#define CLEAR_LATE 1344 // what comes out is so many samples older than what goes in: 56 ms

// Recording: takes the steady noise of the room and the board away, then brings the voice to an even level.
typedef struct clear clear_t;
unsigned clear_size(void);                      // bytes, about 20 KB. The caller provides them
void clear_start(clear_t *c);
void clear_voice(clear_t *c, short *s, int n);  // in place. n is a multiple of CLEAR_STEP

// Playing: suits a voice to a speaker the size of a fingernail. Deep tones only make it rattle, and consonants need help.
typedef struct { float a[2][2]; } small_t; // starts as zeros
void clear_play(small_t *p, short *s, int n);   // in place
short clear_soft(float v);                      // a sample that fits: what is too loud bends instead of breaking
