// Draws the worlds, rocks, ships and lights. Everything of one picture is put in a list, which both cores then draw in strips.
#pragma once
#include "app.h"
#include "game.h"
#include "pictures.h"
extern const uint8_t *art; // trader.bin
typedef struct { float x, y, z; } v3_t;
enum { RAIDER = SHIPS, PATROL_SHIP, BASE_SHIP }; // after the ships one can buy

typedef struct { const uint8_t *pal, *tex; int w, h; } look_t;
size_t worlds_need(void);                       // worlds.c: bytes for the pictures of worlds that are made here
void worlds_memory(uint8_t *p);
void worlds_new(void);                          // other worlds than before
bool worlds_grow(int n, int want);
void worlds_look(int world, look_t *l);
bool art_memory(void *mem, size_t n);          // what the launcher lends. 0: taken back
void art_sky(uint32_t tint, uint32_t other, int seed);         // the stars and the dust behind everything, in two colours. Only worked out again when it changes
void art_clear(void);                          // a new list. Later things cover earlier ones
void art_ball(int world, float x, float y, float r, float turn, float lightx, float lighty, bool moves);
void art_rock(int kind, float turn, float x, float y, float size, float light, uint32_t rgb); // light 0 to 1: far ones are dark
void art_glow(float x, float y, float r, uint32_t rgb, float strength); // adds light
void art_line(float x0, float y0, float x1, float y1, float w, uint32_t rgb, float strength);
extern uint32_t art_look; // what the raider is made from, and the starbase: its seed, and its place in WORLD in the top byte
extern float art_spin;
void art_base(int world, float x, float y, float size);
void art_ship(int kind, int parts, float x, float y, float size, float roll, float pitch, float yaw, float flame); // one in each picture. size: width in pixels
int art_changed(rect_t *out);                  // what differs from the picture before
void art_all(void);                            // draw all of it next time
void art_draw(uint16_t *px, int stride, rect_t c);
