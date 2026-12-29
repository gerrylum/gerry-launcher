// The slot for the memory card. Only the card task calls these.
#pragma once
#include <stdbool.h>
#define SD_PATH "/sd"
bool sd_check(void);    // looks for a card, or whether it is still there. True if that changed
int sd_state(void);     // CARD_NONE, CARD_UNREADABLE or CARD_READY
int sd_size_mb(void);
void sd_slower(void);   // something went wrong: continue at half the speed
void sd_forget(void);   // so that sd_check() starts over
