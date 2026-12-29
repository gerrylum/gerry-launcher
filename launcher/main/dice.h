// Dice with real physics, drawn in 3D. Portable C, a port of the dice roller design.
#pragma once
#include "glass.h"
#include "sound.h"

#define TRAY_H 330
#define MAX_DICE 6
#define DICE_THEMES 7 // six ready-made ones and the person's own
#define DICE_BODIES 6
#define DICE_INKS 5
#define DICE_LETTERS 6
#define PERCENT 100   // as sides: two ten-sided dice, one with 00 to 90 and one with 0 to 9, for 1 to 100
typedef struct { uint8_t theme, sides, count, body, ink, letters; } dice_set_t;

#define DICE_POOL (20 * 128 * 128 * 15 / 4)
bool dice_init(const void *bin, void *(*alloc)(size_t));      // dice.bin, readable for good
void dice_pool(void *mem);                                    // DICE_POOL bytes for the pictures of the sides, or 0 to give them up
const char *dice_theme(int i);
uint32_t dice_body(int i);
uint32_t dice_ink(int i);
void dice_use(const dice_set_t *s);                           // the dice in the tray. New sides or a new count puts down new dice
void dice_toss(void);
void dice_shake(float dx, float dy);                          // the tray moved by this many pixels, y down
void dice_let_go(void);                                       // the shaking ended: throw
bool dice_motion(float gx, float gy, float gz, float dt);     // the board moved: g without gravity. True while it is being shaken
bool dice_step(float dt);                                     // true while they roll
int dice_knocks(knock_t *o, int most);                         // the bounces since the last call, for the sound
int dice_total(void);                                         // -1 while they roll

// Before drawing: works out this frame and which areas changed (up to 13, in the picture's own pixels). size 0 is the
// tray, else one die of the given theme turning on black, in a square of that many pixels.
int dice_frame(const dice_set_t *look, int size, float turn, rect_t *changed);
void dice_panel(rect_t r);                                    // the opening app's edges
void dice_draw(const op_t *op, const strip_t *d, rect_t c);   // p: x, y of the picture, two unused, radius of the panel's corners or 0 once it is open
bool dice_bake(const dice_set_t *look);                       // makes one more picture for these dice, false when all are there
