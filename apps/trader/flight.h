// Flying from world to world. Every trip is made up as it starts: its hazards, its scenery, its pirates and what is met on the way.
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { TRIP, FIGHT, CHASE, RACE };
enum { DRIFT, WALLS, TRAIL, GATES, COMETS, STORM, MINES, GIANTS, NETS, STRETCHES, DOCKING = STRETCHES }; // what a part of the way is like
typedef struct {
    int kind, to, foe;       // foe: how the other ship looks
    float t, last;           // seconds, and how many there are
    int found, hits, lost;   // credits picked up, and crates that fell out
    bool over, beaten, dead;
    float foe_left;          // 1 to 0
    float event_at;          // when something is met, 0 for never. The one who calls sets it to 0 afterwards
    int plan[7], nplan, part; // the parts of the way
    float part_since;
    uint32_t tint[2];        // colours of the dust on this way
    int sky;
    int rings, missed;       // on the way into a starbase
    float wind;
    struct { bool hit, catch_, shot, boom, gate, ring, miss, pass, theirs; } heard; // since the last step
} flight_t;
extern flight_t F;
extern const char *const STRETCH[STRETCHES + 1];
typedef struct { char name[20]; uint32_t look; float tough, wild, pace; int guns; } pirate_t; // look: a number that the ship is made from. guns: 0 single shots, 1 pairs, 2 bursts
extern pirate_t P;
void pirate_make(uint32_t luck);
void flight_start(int kind, int to, int foe, uint32_t luck);
void flight_resume(void);                        // after something was met
void flight_steer(float dx, float dy);           // the finger moved by so many pixels
void flight_step(float dt, float tiltx, float tilty);
float flight_power(void);                        // how hard the engine works, 1 is cruising
void flight_draw(void);                          // into art's list
