// Host check: replays every recorded frame through glass.c and compares it with the mockup.
#include "../main/glass.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint16_t fb[SCR_W * SCR_H], buf[14720], lens[28000];
static size_t used;
static void *grab(size_t n) { static uint8_t pool[8 << 20] __attribute__((aligned(16))); void *p = pool + used; used += (n + 15) & ~(size_t)15; return used <= sizeof pool ? p : 0; }
static void bake(const trace_t *t, scene_t *s)
{
    for (int g = 0; g < t->ngest; g++) { const uint8_t *p; int nf; trace_gesture(t, g, &p, &nf); while (nf--) { frame_t f; p = trace_next(p, &f); if (!prepare(s, &f, grab)) { puts("prepare failed"); exit(1); } } }
    printf("prepared %d colours, %d corners, %d edges, %d digits, %zu KB\n", s->nfrost, s->ncorner, s->nside, s->ndigit, used >> 10);
}
int main(int c, char **v)
{
    FILE *f = fopen(v[1], "rb"); fseek(f, 0, 2); long n = ftell(f); rewind(f);
    void *d = aligned_alloc(16, (n + 15) & ~15); if (fread(d, 1, n, f) != (size_t)n) return 1;
    static asset_t A[700]; trace_t t; if (!trace_open(&t, d, A, 700) || sizeof(op_t) != 28 || sizeof(lens_t) != 28) return puts("bad trace"), 1;
    glass_init(); static scene_t s; s.wall = trace_wall(&t, 0); s.blur = trace_wall(&t, 1); s.assets = A; bake(&t, &s); tint_t tn = { 0 }; int bad = 0;
    for (int g = 0; g < t.ngest; g++) {
        const uint8_t *p; int nf; const char *name = trace_gesture(&t, g, &p, &nf); double worst = 0, sum = 0; int cnt = 0;
        for (int i = 0; i < nf; i++) {
            frame_t fr; p = trace_next(p, &fr);
            if (fr.lens) { rect_t b = lens_box(fr.lens); strip_t ls = { lens, b.x1 - b.x0, b }; if (ls.stride * (b.y1 - b.y0) > 28000) return puts("lens too big"), 1; compose(&s, &fr, &ls, &tn); }
            rect_t cutup[96]; int nr = fr.nrects; const rect_t *rs = fr.rects; if (fr.lens) { nr = cut_lens(&fr, cutup, 96); rs = cutup; }
            for (int r = 0; r < nr; r++) {
                rect_t R = rs[r]; int w = R.x1 - R.x0, h = (14720 / w) & ~1;
                for (int y = R.y0; y < R.y1; y += h) {
                    strip_t st = { buf, w, { R.x0, y, R.x1, y + h < R.y1 ? y + h : R.y1 } };
                    if (fr.lens && r == 0) draw_lens(&fr, lens, &st); else compose(&s, &fr, &st, &tn);
                    for (int q = st.r.y0; q < st.r.y1; q++) memcpy(fb + q * SCR_W + R.x0, buf + (q - st.r.y0) * w, w * 2);
                }
            }
            char path[300]; snprintf(path, 300, "%s/ref_%d_%d.rgba", v[2], g, i); FILE *rf = fopen(path, "rb");
            if (rf) {
                static uint8_t px[SCR_W * SCR_H * 4]; if (fread(px, 1, sizeof px, rf) != sizeof px) return 1; fclose(rf);
                double e = 0; long big = 0; static uint8_t o[SCR_W * SCR_H * 3];
                for (int k = 0; k < SCR_W * SCR_H; k++) { int q = fb[k], C[3] = { (q >> 11) * 255 / 31, (q >> 5 & 63) * 255 / 63, (q & 31) * 255 / 31 }, m = 0;
                    for (int j = 0; j < 3; j++) { int z = abs(C[j] - px[k * 4 + j]); e += z; if (z > m) m = z; o[k * 3 + j] = C[j]; } if (m > 48) big++; }
                e /= SCR_W * SCR_H * 3; sum += e; cnt++; if (e > worst) worst = e; double bp = big * 100.0 / (SCR_W * SCR_H);
                if (bp > 1) { printf("  %s frame %d: %.2f%% pixels differ visibly\n", name, i, bp); bad++; }
                snprintf(path, 300, "%s/out_%d_%d.ppm", v[2], g, i); rf = fopen(path, "wb"); fprintf(rf, "P6 %d %d 255\n", SCR_W, SCR_H); fwrite(o, 1, sizeof o, rf); fclose(rf);
            }
        }
        printf("%-16s %3d frames, mean error %.2f of 255, worst frame %.2f\n", name, nf, cnt ? sum / cnt : 0, worst);
    }
    return bad != 0;
}
