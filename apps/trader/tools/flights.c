// Flies many trips with a simple pilot, to see how hard they are. cc -w -I. -I../../sdk tools/flights.c game.c -lm -o /tmp/flights && /tmp/flights
#include <math.h>
#include <stdio.h>
#include "../flight.c"
void art_ball(int a, float b, float c, float d, float e, float f, float g, bool h) {} void art_rock(int a, float b, float c, float d, float e, float f) {} void art_glow(float a, float b, float c, uint32_t d, float e) {} void art_line(float a, float b, float c, float d, float e, uint32_t f, float g) {} void art_ship(int a, float b, float c, float d, float e, float f, float g, float h) {}
static void pilot(float skill) // looks at what comes, moves as fast as a finger
{
    float bx = x, by = y, best = 1e9f;
    for (float X = -1.6f; X < 1.7f; X += .4f) for (float Y = -1.8f; Y < 1.9f; Y += .4f) {
        float bad = hypotf(X - x, Y - y) * .15f;
        for (int i = 0; i < LEN(rock); i++) if (rock[i].used && rock[i].z > SHIP_Z && rock[i].z < 16) { const float d = hypotf(rock[i].x - X, rock[i].y - Y) - rock[i].size * .8f - .4f; if (d < 0) bad += 3 + 20 / rock[i].z; }
        for (int i = 0; i < LEN(bolt); i++) if (bolt[i].life > 0 && !bolt[i].mine && hypotf(bolt[i].x + bolt[i].vx * (SHIP_Z - bolt[i].z) / bolt[i].vz - X, bolt[i].y + bolt[i].vy * (SHIP_Z - bolt[i].z) / bolt[i].vz - Y) < .6f) bad += 3;
        if (F.kind == FIGHT) bad += hypotf(X - foex, Y - foey) * 1.2f;
        for (int i = 0; i < LEN(can); i++) if (can[i].used && can[i].z > SHIP_Z && can[i].z < 14) bad += hypotf(X - can[i].x, Y - can[i].y) * .5f;
        if (bad < best) best = bad, bx = X, by = Y;
    }
    const float d = hypotf(bx - px, by - py), k = d > 0 ? fminf(1, skill / 60 / d) : 0;
    flight_steer((bx - px) * k / .0155f, (by - py) * k / .0155f);
}
int main(void)
{
    static const char *const N[] = { "trip", "fight", "chase" }; static const float K[] = { 0, 2, 5 };
    for (int day = 3; day < 60; day += 25) for (int kind = 0; kind < 3; kind++) for (int k = 0; k < 3; k++) for (int p = 0; p < 2; p++) {
        int dead = 0, beaten = 0; float hull = 0, found = 0, lost = 0, t = 0;
        for (int s = 0; s < 200; s++) { game_new(s); S.day = day; S.cargo[1] = 20; S.parts = p * 0xA8 /* two better parts */; flight_start(kind, s % 8, RAIDER); while (!F.over) { if (k) pilot(K[k]); flight_step(1 / 120.f, 0, 0); } dead += F.dead; beaten += F.beaten; hull += HULL - S.hull; found += F.found; lost += F.lost; t += F.t; }
        printf("day %2d %-5s %s, %s: %3.0f%% of the hull, lost %3d%%, beaten %3d%%, found %3.0f, crates lost %4.1f, %2.0f s\n", day, N[kind], (const char *[]){ "nobody steers", "slow finger  ", "quick finger " }[k], p ? "better ship" : "first ship ", hull / 200, dead / 2, beaten / 2, found / 200, lost / 200, t / 200);
    }
}
