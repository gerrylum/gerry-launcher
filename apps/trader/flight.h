// Flying from world to world: rocks to dodge, canisters to catch, and pirates to shoot at or to run from.
#pragma once
#include <stdbool.h>
enum { TRIP, FIGHT, CHASE };
typedef struct {
    int kind, to, foe;       // foe: how the other ship looks
    float t, last;           // seconds, and how many there are
    int found, hits, lost;   // credits picked up, and crates that fell out
    bool over, beaten, dead;
    float foe_left;          // 1 to 0
    struct { bool hit, catch_, shot, boom; } heard; // since the last step
} flight_t;
extern flight_t F;
void flight_start(int kind, int to, int foe);
void flight_steer(float dx, float dy);           // the finger moved by so many pixels
void flight_step(float dt, float tiltx, float tilty);
void flight_draw(void);                          // into art's list
