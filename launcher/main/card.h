// The memory card: finds the apps on it and brings one at a time into memory. A task of its own does the slow parts.
#pragma once
#include "shelf.h"
void card_start(void);
bool card_read(shelf_t *out);      // true once when the card or its apps changed. Then stop using the old ones and call:
void card_taken(void);
void card_load(int i);             // app i of the shelf that was taken last. The app before it must not be in use any more
bool card_loaded(int *i, app_main_t *start, const char **why); // true once when that is done. start is 0 if it failed
void *card_alloc(size_t n);        // slow memory for the loaded app, freed with it
int card_free_mb(void);            // -1 while not known
void card_measure(void);           // how much is free. For whoever keeps the card, see sdcard.h, and changed what is on it
void card_look(void);              // look at the card again now
