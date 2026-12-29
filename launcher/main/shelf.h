// What the launcher knows about the memory card and its apps. ui.c only reads it; card.c fills it in.
#pragma once
#include "app.h"
#include "package.h"

#define MAX_SHELF 12
#define ICON_KEPT 46968 // bytes: 78, 74 and 64 px, the sizes at which icons rest
#define MAX_BAD 4
enum { CARD_NONE, CARD_UNREADABLE, CARD_READY };
typedef struct { char id[16], name[20], file[40]; uint8_t tint[4]; bool plain; uint32_t version, size, stamp; const uint8_t *icon; } shelf_app_t;
typedef struct {
    int state, n, nbad, more;                       // more: apps that found no room
    int size_mb;
    shelf_app_t app[MAX_SHELF];
    struct { char file[24]; const char *why; } bad[MAX_BAD]; // files that are not usable
} shelf_t;
typedef const app_t *(*app_main_t)(const os_t *os);

// package.c: checks and prepares what was read from the card. Portable C
void icon_pick(uint8_t *kept, const uint8_t *all);                  // ICON_KEPT out of ICON_BYTES
const char *package_check(const package_t *h, uint32_t file_size);  // 0 if fine, else why not
uint32_t crc_more(uint32_t crc, const void *data, size_t n);        // start with 0
bool package_link(const package_t *h, uint8_t *image, uint8_t *fast, const uint32_t *addr, uint32_t code_shift); // code_shift: from where memory is read to where it is run
