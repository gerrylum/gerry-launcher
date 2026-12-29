// The app file on the card, written by build.py: this header, the icon, the program, what goes into fast memory, the list of addresses.
#pragma once
#include <stdint.h>
#define PACKAGE_MAGIC 0x50504147 // "GAPP"
#define ICON_SIZES 20            // 40 to 78 px in steps of 2, each as RGB565 and then 8-bit opacity
#define ICON_BYTES 216840
enum { APP_PLAIN = 1 };          // flags: a black screen of its own, without the launcher's glass, name and clock
typedef struct {
    uint32_t magic;
    uint16_t header_size, api;
    char id[16], name[20];       // id: for what it saves. Both end with 0
    uint8_t tint[4];             // the glass behind the app: colour in 0 to 255, then the strength
    uint32_t flags, version;
    uint32_t icon_size, icon_crc;
    uint32_t image, zero;        // slow memory: bytes in the file, then bytes of zeros. The program is at its start
    uint32_t fast, fast_zero;    // fast memory, the same
    uint32_t naddr;              // addresses to correct: offset (from fast on: image + offset) | what it points at, an ADDR_
    uint32_t entry;              // offset of app_entry
    uint32_t crc;                // of image, fast and addresses
    uint32_t reserved[3];
    uint32_t header_crc;         // of everything above
} package_t;
_Static_assert(sizeof(package_t) == 108, "the file format");
enum { ADDR_CODE, ADDR_DATA, ADDR_FAST }; // code is the image as the processor runs it, data the same image as it reads and writes it
