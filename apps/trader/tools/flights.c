// Flies many trips with a simple pilot, to see how hard they are. cc -w -I. -I../../sdk tools/flights.c game.c -lm -o /tmp/flights && /tmp/flights
#include <math.h>
#include <stdio.h>
#include "../flight.c"
void art_base(int a, float b, float c, float d) {} void art_ball(int a, float b, float c, float d, float e, float f, float g, bool h) {} void art_rock(int a, float b, float c, float d, float e, float f, uint32_t g) {} void art_glow(float a, float b, float c, uint32_t d, float e) {} void art_line(float a, float b, float c, float d, float e, uint32_t f, float g) {} uint32_t art_look; void art_ship(int a, int z, float b, float c, float d, float e, float f, float g, float h) {}
static void pilot(float skill) // looks at what comes, moves as fast as a finger
{
    float bx = x, by = y, best = 1e9f;
    for (float X = -1.6f; X < 1.7f; X += .4f) for (float Y = -1.8f; Y < 1.9f; Y += .4f) {
        float bad = hypotf(X - x, Y - y) * .15f;
        for (int i = 0; i < LEN(obj); i++) if (obj[i].used && obj[i].z > SHIP_Z && obj[i].z < 16) {
            const obj_t *o = &obj[i]; const float T = (o->z - SHIP_Z) / boost / (o->what == COMET ? 1.25f : 1), ox = o->x + o->vx * T, oy = o->y + o->vy * T, a = o->turn + o->spin * T * 6.28f;
            const float d = o->what == GATE || o->what == RING ? 1 : o->what == NET ? fabsf(-(X - ox) * sinf(a) + (Y - oy) * cosf(a)) - .5f : hypotf(ox - X, oy - Y) - o->size * .8f - .42f;
            if (o->what == GATE || o->what == RING) bad += hypotf(ox - X, oy - Y) * .6f; else if (d < 0) bad += 3 + 20 / o->z;
        }
        for (int i = 0; i < LEN(bolt); i++) if (bolt[i].life > 0 && !bolt[i].mine && hypotf(bolt[i].x + bolt[i].vx * (SHIP_Z - bolt[i].z) / bolt[i].vz - X, bolt[i].y + bolt[i].vy * (SHIP_Z - bolt[i].z) / bolt[i].vz - Y) < .6f) bad += 3;
        if (F.kind == FIGHT) bad += hypotf(X - foex, Y - foey) * 1.2f;
        for (int i = 0; i < LEN(can); i++) if (can[i].used && can[i].z > SHIP_Z && can[i].z < 14) bad += hypotf(X - can[i].x, Y - can[i].y) * .5f;
        if (bad < best) best = bad, bx = X, by = Y;
    }
    const float d = hypotf(bx - px, by - py), k = d > 0 ? fminf(1, skill / 60 / d) : 0;
    flight_steer((bx - px) * k / .0155f, (by - py) * k / .0155f);
}
static int out; // jumps from home
static void fly(const char *name, int day, int kind, int only, int ship, float speed)
{
    int dead = 0, beaten = 0, clean = 0, two = 0, n = 100; float hull = 0, found = 0, lost = 0, t = 0;
    for (int s = 0; s < n; s++) {
        game_new(s); S.day = day; S.sx = out; arrive_at_star(); S.cargo[1] = 15; S.ship = ship; pirate_make(s * 77); flight_start(kind, s % worlds, RAIDER, s * 7919);
        if (only >= 0) { F.nplan = 2; F.plan[0] = F.plan[1] = only; F.last = 14; }
        while (!F.over) { if (speed) pilot(speed); flight_step(1 / 60.f, 0, 0); }
        dead += F.dead; clean += !F.hits; two += F.hits <= 2; beaten += F.beaten; hull += HULL - S.hull; found += F.found; lost += F.lost; t += F.t;
    }
    printf("out %2d day %2d %-14s %-7s %-13s: %3.0f%% of the hull, lost %3d%%, beaten %3d%%, found %3.0f, crates lost %4.1f, %2.0f s, no hit %3d%%, up to two %3d%%\n", out, day, name, SHIP[ship].name, speed ? speed > 3 ? "quick finger" : "slow finger" : "nobody steers", hull / n, dead * 100 / n, beaten * 100 / n, found / n, lost / n, t / n, clean * 100 / n, two * 100 / n);
}
int main(int c, char **v)
{
    for (int i = 0; i < SHIPS; i++) for (int q = 0; q < 2; q++) { // into the starbase at home
        int good = 0, bad = 0, over = 0, dead = 0, rings = 0, missed = 0; float t = 0;
        for (int s = 0; s < 400; s++) { game_new(s); S.day = 20; S.ship = i; flight_start(TRIP, worlds, 0, s * 7919); F.event_at = 0; while (!F.over) { pilot(q ? 2.5f : 5); flight_step(1 / 60.f, 0, 0); } dead += F.dead; rings += F.rings; missed += F.missed; t += F.t; good += F.missed * 5 <= F.rings; bad += F.missed * 2 > F.rings; }
        printf("docking, %s, %s finger: %.1f rings, %.1f missed, %d%% well, %d%% badly, %d%% dead, %.0f s\n", SHIP[i].name, q ? "slow" : "quick", rings / 400., missed / 400., good / 4, bad / 4, dead / 4, t / 400);
    }
    if (c > 1) return 0; // anything after the name: only the docking
    for (int d = 0; d < 6; d++) for (int k = TRIP; k <= RACE; k++) for (int s = 0; s < 3000; s++) { game_new(s); S.day = d; pirate_make(s); flight_start(k, 1, RAIDER, s * 7919 + k); } // each of them must start
    puts("72000 flights started");
    for (int k = 0; k < STRETCHES; k++) { fly(STRETCH[k], 5, TRIP, k, 0, 0); fly(STRETCH[k], 5, TRIP, k, 0, 2.5f); fly(STRETCH[k], 50, TRIP, k, 0, 2.5f); }
    for (int i = 0; i < SHIPS; i++) { fly("any trip", 20, TRIP, -1, i, 2.5f); fly("pirates", 20, FIGHT, -1, i, 2.5f); fly("running", 20, CHASE, -1, i, 2.5f); }
    fly("any trip", 20, TRIP, -1, 0, 5); fly("race", 20, RACE, -1, 0, 5); fly("race", 20, RACE, -1, 1, 5);
    for (out = 4; out < 21; out += 8) for (int i = 0; i < SHIPS; i += 3) { fly("any trip", 60, TRIP, -1, i, 2.5f); fly("pirates", 60, FIGHT, -1, i, 2.5f); fly("running", 60, CHASE, -1, i, 2.5f); }
    return 0;
}
