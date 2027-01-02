// Looks at many stars, to find worlds that lie on each other or names that do not fit. cc -I. tools/stars.c game.c -lm -o /tmp/stars && /tmp/stars
#include "../game.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
int main(void)
{
    long n = 0, stars = 0, close = 0, edge = 0, lengthy = 0, lonely = 0, twice = 0; static char seen[65536]; long names = 0;
    for (int seed = 0; seed < 256; seed += 51) {
        game_new(seed);
        for (int y = -60; y < 61; y++) for (int x = -60; x < 61; x++) {
            S.sx = x; S.sy = y; arrive_at_star(); stars++; n += places;
            uint32_t h = 0; for (const char *c = SUN.name; *c; c++) h = h * 131 + *c; if (!seen[h & 65535]) seen[h & 65535] = 1, names++;
            int ways = 0; for (int j = -1; j < 2; j++) for (int i = -1; i < 2; i++) ways += (i || j) && in_reach(x + i, y + j);
            lonely += ways < 8;
            for (int i = 0; i < places; i++) {
                const world_t *a = &WORLD[i]; lengthy += strlen(a->name) > 8; edge += a->x < 40 || a->x > 328 || a->y - a->r < 56 || a->y + a->r + 40 > 436;
                for (int j = 0; j < i; j++) { const world_t *b = &WORLD[j]; twice += !strcmp(a->name, b->name); const int dx = abs(a->x - b->x), dy = b->y - a->y; close += hypotf(dx, dy) < a->r + b->r + 20 || (dx < 84 && ((dy > 0 && dy < a->r + b->r + 30) || (dy < 0 && -dy < a->r + b->r + 30))); }
            }
        }
    }
    printf("%ld stars with %ld worlds, %ld names of stars. Too close %ld, at the edge %ld, name too long %ld, same name %ld, star without all its neighbours %ld\n", stars, n, names, close, edge, lengthy, twice, lonely);
}
