// The city, the cat and the light, in three moods.
#pragma once
#include "game.h"
#define MOODS 3
typedef struct { v3 dir; float amb[3], dif[3], rim[3], rim_k; } light_t; // for the cat
bool scene_init(const uint8_t *bin, void *(*alloc)(size_t));
void scene_mood(int m);
const char *scene_name(int m);
void scene_draw(void);        // plans the next picture of the game
const uint16_t *scene_logo(int *w, int *h, const uint8_t **alpha);
enum { COAT_BODY, COAT_HEAD, COAT_SIT, COAT_LIMB, COAT_TAIL, COAT_THIGH, COAT_CREAM, COATS };
extern coat_t coat[COATS];
extern uint16_t fur[3 * 64];

enum { SIT, RUNNING, UP, DOWN, SLIDING };
typedef struct { int k; float p, t, tilt, lean, turn; bool shut; } pose_t;
void cat_colours(const light_t *l);
void cat_draw(ctx_t *g, const pose_t *p, v3 at, float yaw, float size);
