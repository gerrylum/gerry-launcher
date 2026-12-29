// Puts a new launcher into the half of the flash memory that is not running. If it does not start properly, the board goes back to this one.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "online.h"

// All of these are called from the network task and wait until it is done. The result is 0, or why it did not work.
const char *updater_begin(const release_t *r, void (*progress)(int percent)); // erases the other half
const char *updater_write(const void *data, size_t n);
const char *updater_finish(void);                // checks it and makes it the one that starts next
void updater_stop(void);                         // after a failure, also after one of the above
int updater_failed_version(void);                // a launcher that was installed but did not start, or 0. From the main task, at the start
void updater_all_well(void);                     // this launcher works: keep it. From the main task
