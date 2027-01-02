// Written by tools/bake.js: where things are in trader.bin
#pragma once
#define TEX_W 320
#define TEX_H 160
#define ROCK_W 64
#define ROCK_TURNS 12
#define AT_WORLDS 0
#define AT_ROCKS 425984
#define DUST_W 47
#define DUST_H 57
#define AT_DUST 524288
#define GOOD_SIZES 3
static const uint8_t GOOD_W[GOOD_SIZES] = { 32,56,84 };
#define AT_GOODS 526976
enum { SIGN_TRADE,SIGN_SHIP,SIGN_MAP,SIGN_BACK,SIGN_NEXT,SIGN_UP,SIGN_DOWN, SIGNS };
static const struct { uint8_t w; uint32_t at; } SIGN[SIGNS] = { { 40, 728864 },{ 40, 730464 },{ 40, 732064 },{ 28, 733664 },{ 28, 734448 },{ 16, 735232 },{ 16, 735488 } };
#define TYPES 4
static const struct { int height, glyphs; uint32_t at; int kerns; uint32_t kern_at; } TYPE[TYPES] = { { 29, 95, 784784, 934, 786304 }, { 34, 95, 855176, 934, 856696 }, { 47, 69, 941656, 854, 942760 }, { 71, 23, 997480, 51, 997848 } };
