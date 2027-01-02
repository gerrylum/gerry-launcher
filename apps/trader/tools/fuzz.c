// Taps and drags at random, to find crashes and things that are not drawn again. From apps/trader:
// M=../../launcher/main; cc -g -O1 -fsanitize=address,undefined -w -DTESTS -I$M -I../../sdk -I. -Wa,-I. tools/fuzz.c app.c game.c flight.c art.c worlds.c sounds.c $M/{ui,weather,glass,zones,release,logins,json,talk_read,tape,clear,sound,package}.c -lm -o /tmp/fuzz && /tmp/fuzz $M <seed> [taps]
#include <stdio.h>
#include "../web/host.c"


static void *file(const char *d, const char *n) { char p[300]; snprintf(p, 300, "%s/%s", d, n); FILE *f = fopen(p, "rb"); fseek(f, 0, 2); long k = ftell(f); rewind(f); void *b = grab(k); if (fread(b, 1, k, f) != (size_t)k) exit(1); fclose(f); return b; }
int test_which(void);
int main(int c, char **v)
{
    save_t *s = &S; const int n = c > 3 ? atoi(v[3]) : 700;
    srand(atoi(v[2]));
    if (!setup(file(v[1], "assets.bin"), file(v[1], "keys.bin"), 0, 0, 600)) return 1;
    double ms = 1e6; int stale = 0, trips = 0, day = 0, lost = 0, won = 0, seen[4] = { 0 }; static uint16_t old[SCR_W * SCR_H];
#define STEP() (ms += 1000 / 60., frame(1 / 60.f, ms))
    for (int i = 0; i < 90; i++) STEP();
    for (int i = 0; i < n; i++) {
        if (i % 15 == 0) open_app(); // a swipe may have left it
        if (i % 4 == 0) { const int q = rand() % 4; static const int P[4][2] = { { 300, 390 }, { 190, 220 }, { 90, 390 }, { 270, 390 } }; down(P[q][0], P[q][1], ms); STEP(); STEP(); up(); STEP(); }
        if (rand() % 12 == 0) for (int k = 0; k < 900; k++) { ms += 1000 / 60.; paint(ui_frame(1 / 60.f, ms)); k += 2; }
        if (rand() % 8 == 0) { // straight to a page that taps seldom reach: a trip, a pirate, the shipyard or something met on the way
            static const int E[] = { 0, 1, 2, 5, 6 }; const int q = rand() % 4;
            if (rand() % 3 == 0) test_star(rand() % 41 - 20, rand() % 41 - 20); s->world = s->world == 1 ? 0 : s->world; if (rand() % 3 == 0 && !cargo_count()) s->ship = rand() % SHIPS, s->parts = rand();
            test_page(q == 0 ? 9 : q == 1 ? 8 : q == 2 ? 12 : 13, q == 0 ? rand() % 9 : q == 1 ? rand() : q == 2 ? rand() % SHIPS : E[rand() % 5]); seen[q]++; if (rand() % 4 == 0) test_page(rand() % 2 ? 14 : 15, 0); else if (rand() % 2) test_page(16 + rand() % 6, rand() % 30); else if (rand() % 4 == 0) test_page(9, 9);
        }
        const float x = rand() % SCR_W, y = rand() % 3 ? rand() % SCR_H : 380; const bool slide = rand() % 3 == 0;
        down(x, y, ms);
        for (int k = 0; k < 4; k++) { STEP(); if (slide && y < 300) move(x + k * (rand() % 41 - 20), y + k * (rand() % 21 - 10), ms); }
        up();
        if (rand() % 200 == 0 && s->credits < 30000) s->credits += rand() % 9000;
        for (int k = rand() % 12; k--;) STEP();
        if (s->day != day) trips++, day = s->day;
        lost += !!(s->flags & LOST); won += !!(s->flags & WON);
        if (s->credits < 0 || s->hull > 100 || cargo_count() > hold_size()) { printf("wrong at %d: %d credits, hull %d, %d crates\n", i, s->credits, s->hull, cargo_count()); return 1; }
        if (i % 10 == 0) { for (int k = 0; k < 90; k++) paint(ui_frame(0, ms)); memcpy(old, fb, sizeof fb); ui_redraw(); paint(ui_frame(0, ms)); int d = 0; for (int k = 0; k < SCR_W * SCR_H; k++) d += abs((old[k] >> 5 & 63) - (fb[k] >> 5 & 63)) > 6; if (d > 3) { stale++; printf("out of date at %d: %d dots, page %d\n", i, d, test_which()); } }
    }
    printf("seed %s: %d trips, %d taps after losing, %d after winning, %d of %d pictures out of date, opened %d trips, %d pirates, %d ships, %d events\n", v[2], trips, lost, won, stale, n / 10, seen[0], seen[1], seen[2], seen[3]);
}
