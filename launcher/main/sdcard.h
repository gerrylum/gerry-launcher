// The slot for the memory card. The card task calls these.
#pragma once
#include <stdbool.h>
#define SD_PATH "/sd"
bool sd_check(void);    // looks for a card, or whether it is still there. True if that changed
int sd_state(void);     // CARD_NONE, CARD_UNREADABLE or CARD_READY
int sd_size_mb(void);
void sd_slower(void);   // something went wrong: continue at half the speed
void sd_forget(void);   // so that sd_check() starts over
// While another task uses files, it keeps the card: then the calls above leave it alone, also if it is pulled out
void sd_start(void);    // before all others
bool sd_keep(int ms);   // waits up to so long. The same task has to let go
void sd_let_go(void);
int sd_changes(void);   // goes up when a card comes or goes
