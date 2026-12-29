#include <string.h>
#include "shelf.h"

uint32_t crc_more(uint32_t crc, const void *data, size_t n)
{
    static const uint32_t T[16] = { 0, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C };
    const uint8_t *p = data;
    crc = ~crc;
    while (n--) { crc ^= *p++; crc = crc >> 4 ^ T[crc & 15]; crc = crc >> 4 ^ T[crc & 15]; }
    return ~crc;
}
const char *package_check(const package_t *h, uint32_t file_size)
{
    if (h->magic != PACKAGE_MAGIC) return "not an app";
    if (h->api > APP_API) return "needs a newer launcher";
    if (h->api < APP_API) return "made for an older launcher";
    if (h->header_size != sizeof *h || crc_more(0, h, sizeof *h - 4) != h->header_crc) return "damaged, copy it again";
    const uint32_t most = 3 << 20;
    if (h->image > most || h->zero > most || h->image + h->zero > most || h->fast > 32768 || h->fast_zero > 32768 || h->fast + h->fast_zero > 32768 || h->naddr > most / 4
        || h->image % 4 || h->fast % 4 || h->entry >= h->image || h->icon_size != ICON_BYTES || !memchr(h->id, 0, sizeof h->id) || !memchr(h->name, 0, sizeof h->name) || !h->id[0] || strlen(h->id) > 12) return "not usable";
    if (file_size != sizeof *h + h->icon_size + h->image + h->fast + h->naddr * 4) return "cut short, copy it again";
    return 0;
}
bool package_link(const package_t *h, uint8_t *image, uint8_t *fast, const uint32_t *addr, uint32_t code_shift)
{
    // build.py linked for these addresses
    const uint32_t move[3] = { (uint32_t)(uintptr_t)image + code_shift - 0x42000000, (uint32_t)(uintptr_t)image - 0x3C000000, (uint32_t)(uintptr_t)fast - 0x3FC90000 };
    for (uint32_t i = 0; i < h->naddr; i++) {
        uint32_t at = addr[i] & ~3u, kind = addr[i] & 3;
        if (kind > 2 || at >= h->image + h->fast) return false;
        *(uint32_t *)(at < h->image ? image + at : fast + at - h->image) += move[kind];
    }
    return true;
}
_Static_assert(ICON_KEPT == (78 * 78 + 74 * 74 + 64 * 64) * 3, "the three sizes");
void icon_pick(uint8_t *kept, const uint8_t *all) // the file has them in ascending order
{
    static const uint8_t W[3] = { 78, 74, 64 };
    for (int i = 0; i < 3; i++) {
        const uint8_t *p = all;
        for (int w = 40; w < W[i]; w += 2) p += w * w * 3;
        memcpy(kept, p, W[i] * W[i] * 3);
        kept += W[i] * W[i] * 3;
    }
}
