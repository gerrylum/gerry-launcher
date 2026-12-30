// Runs the game on a PC, saves pictures of it and lets it play itself. Add any fourth argument for 150 games.
// cc -g -O1 -fsanitize=address,undefined -I../../sdk -I. tools/test.c r3d.c city.c cat.c game.c -lm -o test && ./test rascal.bin <pictures folder>
#include "../scene.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint16_t px[SCR_W * SCR_H];
static void picture(const char *name)
{
    scene_draw();
    for (int y = 0; y < SCR_H; y += 20) r3d_draw(px, SCR_W, (rect_t){ 0, y, SCR_W, y + 20 > SCR_H ? SCR_H : y + 20 });
    if (!name) return;
    char f[200];
    snprintf(f, sizeof f, "%s.ppm", name);
    FILE *o = fopen(f, "wb");
    fprintf(o, "P6 %d %d 255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) { const uint8_t c[3] = { (px[i] >> 11) * 255 / 31, (px[i] >> 5 & 63) * 255 / 63, (px[i] & 31) * 255 / 31 }; fwrite(c, 3, 1, o); }
    fclose(o);
}
static void *get(size_t n) { return calloc(1, n); }
int main(int c, char **v)
{
    FILE *f = fopen(v[1], "rb");
    static uint8_t bin[1 << 20] __attribute__((aligned(16)));
    if (!f || !fread(bin, 1, sizeof bin, f) || !scene_init(bin, get) || !r3d_memory(malloc(700000), 700000)) return 1;
    char name[200];
    for (int m = 0; m < MOODS; m++) for (int s = 0; s < SIZES; s++) {
        opt.size = s; scene_mood(m);
        game_reset(5); G.state = TITLE; G.t = 1;
        snprintf(name, sizeof name, "%s/m%d_s%d_title", v[2], m, s); picture(name);
        G.state = RUN; G.t = 0;
        for (int i = 0, k = 0; k < 4 && i < 20000; i++) { game_auto(); game_step(1 / 60.f); if (G.state != RUN) game_reset(5 + i); if (i == 130 || i == 330 || i == 520 || i == 760) { snprintf(name, sizeof name, "%s/m%d_s%d_%d", v[2], m, s, k++); picture(name); float a, b; int n; r3d_took(&a, &b, &n); if (!m) printf("size %d: %d shapes\n", s, n); } }
    }
    int fell = 0, bonk = 0, full = 0, most = 0;
    for (int s = 1; s <= (c > 3 ? 150 : 8); s++) { game_reset(s); for (int i = 0; i < 7200 && G.state == RUN; i++) { game_auto(); game_step(1 / 60.f); if (i % 97 == 0) { picture(0); float a, b; int n; r3d_took(&a, &b, &n); most = n > most ? n : most; } } if (G.state == RUN) full++; else if (G.bonk) bonk++; else fell++; }
    printf("two minutes: %d, hit something: %d, fell: %d, most shapes %d\n", full, bonk, fell, most);
}
