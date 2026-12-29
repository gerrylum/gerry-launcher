// Reads the note that comes with every launcher on GitHub, written by tools/release.py. Portable C.
#include "online.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool read_release(const char *s, release_t *r)
{
    memset(r, 0, sizeof *r);
    int notes = 0, hex = 0;
    while (*s) {
        size_t n = strcspn(s, "\r\n");
        char line[100];
        snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line ? n : sizeof line - 1), s);
        if (!strncmp(line, "version ", 8)) r->version = atoi(line + 8);
        else if (!strncmp(line, "name ", 5)) snprintf(r->name, sizeof r->name, "%.*s", (int)strspn(line + 5, "0123456789."), line + 5); // becomes part of an address, so nothing else
        else if (!strncmp(line, "size ", 5)) r->size = strtoul(line + 5, 0, 10);
        else if (!strncmp(line, "sha256 ", 7)) for (hex = 0; hex < 32; hex++) { unsigned v; if (sscanf(line + 7 + hex * 2, "%2x", &v) != 1) break; r->sha[hex] = v; }
        else if (!strncmp(line, "note ", 5) && notes < NOTES) plain_text(r->note[notes++], line + 5, sizeof r->note[0]);
        s += n;
        while (*s == '\r' || *s == '\n') s++;
    }
    if (!r->name[0]) snprintf(r->name, sizeof r->name, "%d", r->version % 10000); // as it was up to launcher 8
    return r->version > 0 && r->version < 10000 && r->size > 100000 && r->size < 16 << 20 && hex == 32;
}
