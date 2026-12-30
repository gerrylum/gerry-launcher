// The recorder: records to the memory card and plays from it. ui.c shows what is in here; recorder.c fills it in.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TAPES 100                     // so many are shown, the newest ones
#define TAPE_NAME 64
enum { TAPE_UNMEASURED = -1, TAPE_FOREIGN = -2 };
typedef struct { char file[TAPE_NAME]; int ms; } tape_t; // ms: or one of the above
typedef struct { int n, more; tape_t t[TAPES]; } tapes_t; // newest first, then those with a name of their own. more: ones that found no room
enum { TAPE_RESTS, TAPE_STARTS, TAPE_RECORDS, TAPE_PLAYS };
typedef struct {
    int state;
    int ms;            // recorded so far, or where it plays
    int beat;          // goes up with every new level
    float level;       // of the microphone, 0 to 1
    int turn;          // of the last order to play
    const char *why;   // what went wrong, until the next recording
    bool card, known;  // a usable card is in; what is on it was read
} rec_t;
enum { TAPE_RECORD, TAPE_STOP, TAPE_PLAY, TAPE_HUSH, TAPE_DELETE, TAPE_LOOK }; // STOP ends a recording and keeps it, HUSH ends playing
typedef struct { int what, turn, ms; char file[TAPE_NAME]; } tape_order_t; // ms: where to begin

// recorder.c
void recorder_start(void);
void recorder_ask(const tape_order_t *o); // from the screens, never waits
bool recorder_read(rec_t *r);             // copies the state if it changed since the last call
bool recorder_list(tapes_t *t);           // the same for the list
void recorder_finish(void);               // before a restart: waits until a recording is safe

// tape.c: the files. Portable C
#define TAPE_HZ 24000                     // 16 bits, mono
#define TAPE_HEAD 512                     // so the sound lies in whole sectors of the card
void tape_head(uint8_t head[TAPE_HEAD], uint32_t bytes);  // of a WAV file with so much sound. 0: not known yet, up to the end of the file
bool tape_check(const uint8_t *head, size_t n, uint32_t file_size, uint32_t *from, uint32_t *bytes, bool *whole); // where the sound is. False if this is nothing the recorder can play. whole: the head is as it should be
void tape_name(char out[TAPE_NAME], int year, int month, int day, int hour, int min, int sec);
bool tape_when(const char *file, int when[6]); // the same backwards. False if somebody gave it a name
int tape_enlist(tapes_t *t, const char *file, int ms);    // in its place, -1 if there is none for it
void tape_remove(tapes_t *t, const char *file);
