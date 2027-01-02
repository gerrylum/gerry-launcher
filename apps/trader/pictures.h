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
enum { SIGN_TRADE,SIGN_SHIP,SIGN_MAP,SIGN_PARTS,SIGN_DICE,SIGN_CRATE,SIGN_BACK,SIGN_NEXT,SIGN_UP,SIGN_DOWN, SIGNS };
static const struct { uint8_t w; uint32_t at; } SIGN[SIGNS] = { { 40, 728864 },{ 40, 730464 },{ 40, 732064 },{ 40, 733664 },{ 40, 735264 },{ 40, 736864 },{ 28, 738464 },{ 28, 739248 },{ 16, 740032 },{ 16, 740288 } };
#define TYPES 4
static const struct { int height, glyphs; uint32_t at; int kerns; uint32_t kern_at; } TYPE[TYPES] = { { 29, 95, 789584, 934, 791104 }, { 34, 95, 859976, 934, 861496 }, { 47, 69, 946456, 854, 947560 }, { 71, 23, 1002280, 51, 1002648 } };
