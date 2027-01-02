// What is heard. The launcher plays nothing but knocks, so an engine is a row of slow, deep ones that run into each other, and a laser a few that fall in pitch.
#pragma once
#include "app.h"
enum { HEAR_SHOT, HEAR_THEIRS, HEAR_HIT, HEAR_BOOM, HEAR_CATCH, HEAR_GATE, HEAR_RING, HEAR_MISS, HEAR_PASS, HEAR_ALARM, HEAR_JUMP, HEAR_DOCKED, HEAR_COIN, HEAR_WIN, HEAR_LOSE, HEAR_ROLL, HEAR_STOP };
void sounds_start(void (*knock)(const knock_t *k));
void sounds_engine(int ship, int level, float power, float loud, float dt); // call it in every frame while it runs. power: 0 idles, 1 is cruising
void sounds_wind(float strength, float dt);                                 // of a solar storm
void hear(int what);
