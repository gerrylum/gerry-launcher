// What there is at many places, whether swapping or a job pays too well, and what the games give back. cc -w -I. -I../../sdk tools/places.c game.c flight.c art.c worlds.c sounds.c -Wa,-I. -lm -o /tmp/places && /tmp/places
#include <stdio.h>
#include <stdlib.h>
#include "../app.c"
static void none(void) {} static void no_save(const void *a, size_t n) {} static void no_knock(const knock_t *k) {}
static const os_t OS = { .print = snprintf, .save = no_save, .knock = no_knock, .sound_soon = none };
int main(void)
{
    os = &OS; sounds_start(no_knock);
    int n = 0, no_parts = 0, no_ships = 0, neither = 0, play = 0, bases = 0, stars = 0, all = 0; game_new(3);
    for (int x = -40; x < 41; x++) for (int y = -40; y < 41; y++) {
        S.sx = x; S.sy = y; arrive_at_star(); stars++; bases += places > worlds; int had = 0;
        for (int w = 0; w < places; w++) { int p = 0; for (int i = 0; i < PARTS; i++) p |= sells_part(w, i) << i; had |= p; if (w == worlds) continue; n++; const int k = ships_for_sale(w); no_parts += !p; no_ships += !k; neither += !p && !k; play += games(w) != 0; }
        all += had == 15;
    }
    printf("%d stars, %d%% with a starbase, %d%% with every part somewhere. Of %d worlds %d%% have no parts, %d%% no ships, %d%% neither, %d%% games\n", stars, bases * 100 / stars, all * 100 / stars, n, no_parts * 100 / n, no_ships * 100 / n, neither * 100 / n, play * 100 / n);
    int more = 0; double jobs[3] = { 0 }, days[3] = { 0 }, late = 0;
    for (int s = 0; s < 256; s++) for (int day = 0; day < 60; day += 5) {
        game_new(s); S.world = worlds; S.day = day; S.parts = 1; memset(S.cargo, 0, sizeof S.cargo); S.cargo[s % GOODS] = 20; int was = 20 * swap_value(s % GOODS);
        for (int i = 0; i < 12; i++) { const int g = rand() % GOODS, h = rand() % GOODS; swap(g, h, swap_most(g, h)); }
        int is = 0; for (int g = 0; g < GOODS; g++) is += S.cargo[g] * swap_value(g); more += is > was; if (cargo_count() > hold_size()) puts("too full");
        for (int k = 0; k < 3; k++) { const job_t j = job_offer(k); jobs[k] += j.pay; days[k] += days_to(j.to); late += day + 4 + days_to(j.to) > j.last; }
    }
    printf("swaps that made more: %d. Jobs pay %.0f, %.0f and %.0f in %.1f days, %.0f%% cannot be done if taken on the last day\n", more, jobs[0] / 3072, jobs[1] / 3072, jobs[2] / 3072, days[0] / 3072, late * 100 / 9216);
    for (int k = 0; k < 6; k++) {
        double in = 0, out = 0; int wins = 0; const int N = 200000; game_new(1); S.world = worlds;
        for (int i = 0; i < N; i++) { luck = luck * 31 + (uint32_t)i * 16283u + 7; S.credits = 100000; B.stake = 100; B.on = 0; B.pick = k; page = k < 3 ? PLAY_DICE : k == 3 ? PLAY_REELS : PLAY_ROCKET; game_start(); const float stop = k == 4 ? 1.5f : 4; if (k > 3) while (B.on == 1 && B.x < stop) game_step(1 / 20.f); else while (B.on == 1) game_step(.3f); if (B.on == 1) { const float x = B.x; over((int)(B.stake * x)); } in += 100; out += S.credits - 99900; wins += B.won > 100; }
        printf("%s: gives back %.1f%%, wins %.1f%%\n", (const char *[]){ "under 7", "seven", "over 7", "three crates", "daredevil to 1.5", "daredevil to 4" }[k], out / in * 100, wins * 100. / N);
    }
    return 0;
}
