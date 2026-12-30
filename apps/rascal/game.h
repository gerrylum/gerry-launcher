// The rules of the game and the world it makes up as the cat runs. Distances in world units, a lane is 1.3 wide.
#pragma once
#include "r3d.h"
#define LANE 1.3f
#define RAMP_L 2.6f // a ramp at the end of a roof, and how high it is
#define RAMP_H .75f
#define ROOF_W 2.35f
#define ROOFS 8
#define ROWS 8
#define FISH 50
#define BIRDS 32
#define SIDES_N 26
#define STRINGS 12
#define BITS 48
enum { NOTHING, POT, TALL };
enum { SHORT, PLANKS, RAMP }; // what comes after a roof: a gap to jump over, a long one with two planks, or a long one with a ramp
enum { TITLE, RUN, FALL, OVER };
enum { DUST, SPARK, BIRD };
typedef struct { float z; uint8_t k[3]; bool wash; uint32_t s; } row_t;
typedef struct { float x, y, z; bool gone; } thing_t;
typedef struct { float z, l, y, from; uint32_t s; int after, ramp;  int nrows, nfish, nbirds; row_t row[ROWS]; thing_t fish[FISH], bird[BIRDS]; bool plank; int plank_lane, crack_lane; float pz0, pz1, pya, pyb, broke; } roof_t;
typedef struct { float z0, z1, h, d, top; uint32_t s; } house_t;
typedef struct { float z, a, b; } string_t;
typedef struct { float x, y, z, vx, vy, vz, a; uint8_t k; } bit_t;
typedef struct {
    uint32_t seed, r, dice;
    float far; // where the run ended up, for the score
    float z, t, x, y, vy, vx, slide, coyote, buffer, speed, phase, dead, cam_y;
    int lane, jumps, fish, bonus, state, built, nroofs, nside[2], nstrings, nbits;
    bool ground, dive, soar, shaky, bonk, immortal, fresh;
    roof_t roof[ROOFS];
    house_t side[2][SIDES_N];
    string_t string[STRINGS];
    bit_t bit[BITS];
    struct { bool land, bonk, fish, jump, crack; } heard; // since the last look
} game_t;
extern game_t G;
static inline float lane_x(int l) { return (l - 1) * LANE; }
float rnd1(uint32_t *s); // 0 to 1
void game_reset(uint32_t seed);
void game_start(void);
void game_step(float dt);
void game_jump(void);
void game_move(int d);
void game_down(void);
void game_auto(void);    // plays by itself
int game_metres(void);
int game_score(void);
const roof_t *game_roof(float z);
bool game_floor(float z, float x, float *y);
