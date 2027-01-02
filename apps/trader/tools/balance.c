// Lets simple traders play many games, to see whether the loan can be paid in time. cc -I.. balance.c ../game.c -lm -o /tmp/balance && /tmp/balance
#include "../game.h"
#include <stdio.h>
#include <stdlib.h>
// skill 3: like 2, and changes to a larger ship
// skill 0: buys anything that goes for more at a random world. 1: picks the best single trip from what is usual there. 2: also fills the hold and buys parts
static int ships;
static int from_out = -1, last_day = DAYS, jumps; // for the stars further out: start there without a loan
static int play(int seed, int skill, int *paid_on)
{
    game_new(seed); S.best = 0; srand(seed * 31 + skill);
    if (from_out >= 0) { S.sx = from_out; arrive_at_star(); S.world = 0; S.flags |= WON; S.day = 60; S.credits = 10000; S.parts = 0x15; S.record = from_out; }
    *paid_on = 0;
    for (int trips = 0; S.day <= last_day && trips < 200; trips++) {
        int keep[GOODS] = { 0 };
        for (int g = 0; g < GOODS; g++) if (S.cargo[g]) { if (!keep[g]) trade(g, -S.cargo[g]); }
        if (S.hull < 60) repair();
        if (pay_loan()) { *paid_on = S.day; break; }
        if (skill >= 2) { static const int P[] = { HOLD, ENGINE, HOLD, SHIELD }; for (int i = 0; i < 4; i++) { const int l = part(P[i]) + 1; if (l < 3 && S.credits > part_cost(P[i]) * 2 && S.day < 45) buy_part(P[i]); } }
        if (skill == 3 && S.day < 35 && S.ship == SPARROW && S.credits > ship_price(MULE) + 3000 && buy_ship(MULE)) ships++;
        if (skill == 4 && trips % 6 == 5) { // jumps on, with a hold full of what is wanted there
            int bx = 1, by = 0, bg = -1; float most = 0;
            for (int dx = -1; dx < 2; dx++) for (int dy = -1; dy < 2; dy++) if (dx || dy) { const star_t s = star_at(S.sx + dx, S.sy + dy); if (s.out < SUN.out || s.dear < 0) continue; const float q = (float)usual(s.dear) * 1.4f / price(S.world, s.dear) + s.out * .01f; if (q > most) most = q, bx = dx, by = dy, bg = s.dear; }
            if (bg >= 0) trade(bg, most_to_buy(bg));
            jump(S.sx + bx, S.sy + by); jumps++; travel(S.world); continue;
        }
        int to = rand() % worlds, good = -1; float best = 0;
        for (int w = 0; w < worlds; w++) {
            if (w == S.world || (!skill && w != to)) continue;
            for (int g = 0; g < GOODS; g++) {
                if (!skill && rand() % 2) continue;
                const int n = most_to_buy(g), p = price(S.world, g);
                if (!n) continue;
                const int was = S.cargo[g]; S.cargo[g] = n; int all = 0; { uint8_t c[GOODS]; memcpy(c, S.cargo, GOODS); memset(S.cargo, 0, GOODS); S.cargo[g] = n; all = cargo_worth(w); memcpy(S.cargo, c, GOODS); } S.cargo[g] = was;
                const float gain = (all - n * p - fuel_to(w)) / (float)(skill ? days_to(w) : 1);
                if (gain > best) best = gain, good = g, to = w;
            }
        }
        if (to == S.world) to = (to + 1) % worlds;
        if (good >= 0) trade(good, most_to_buy(good));
        if (skill >= 2) for (int g = GOODS - 1; g >= 0; g--) if (WORLD[to].makes[g] < 0 && WORLD[S.world].makes[g] >= 0 && price(S.world, g) < usual(g) * 1.1f) trade(g, most_to_buy(g));
        const int who = meets(to);
        travel(to);
        if (who != CALM) { int t = tribute(who); S.credits -= t < S.credits ? t : S.credits; }
        if (hurt(skill ? 12 : 22)) wreck();
    }
    return worth();
}
static int churn(void) // trades back and forth on one world. It must never pay
{
    int most = 0;
    for (int s = 0; s < 256; s++) {
        game_new(s); S.credits = 50000; S.parts = s & 3; S.world = s % WORLDS; srand(s);
        for (int i = 0; i < 300; i++) { const int g = s / 8 % GOODS; trade(g, rand() % 2 ? rand() % 40 : -(rand() % 40)); }
        for (int g = 0; g < GOODS; g++) trade(g, -S.cargo[g]);
        if (S.credits - 50000 > most) most = S.credits - 50000;
    }
    return most;
}
int main(void)
{
    printf("most won by trading in one place: %d\n", churn());
    for (int k = 0; k < 5; k++) {
        int won = 0, days = 0, low = 1 << 30, high = -low; long sum = 0;
        for (int s = 0; s < 256; s++) { int d, w = play(s, k, &d); if (d) won++, days += d; sum += w; if (w < low) low = w; if (w > high) high = w; }
        printf("skill %d: %d%% paid, on day %d on average. Worth at the end %ld (%d to %d)\n", k, won * 100 / 256, won ? days / won : 0, sum / 256, low, high);
    }
    { int won = 0, when = 0; long sum = 0; // only carries what starbases want carried, with a flight back each time
      for (int s = 0; s < 256; s++) { game_new(s); S.best = 0; travel(worlds); while (S.day <= DAYS && loan()) {
          int b = -1; if (part(HOLD) < 2 && S.credits > part_cost(HOLD) + 300) buy_part(HOLD); if (S.hull < 60) repair();
          for (int k = 0; k < 3; k++) { const job_t j = job_offer(k); if (j.on && j.n <= free_room() && (b < 0 || j.pay > job_offer(b).pay)) b = k; }
          if (b < 0) { S.day++; if (S.credits >= LOAN) pay_loan(); continue; }
          job_take(b); const int to = job_now().to; bool late; const int who = meets(to); travel(to); if (who) S.credits -= tribute(who) < S.credits ? tribute(who) : S.credits; job_arrive(&late); if (hurt(12)) wreck(); pay_loan(); travel(worlds); if (hurt(12)) wreck(); pay_loan(); }
          if (!loan()) won++, when += S.day; sum += worth(); }
      printf("only jobs: %d%% paid, on day %d, worth %ld\n", won * 100 / 256, won ? when / won : 0, sum / 256); }
    printf("larger ships bought: %d\n", ships);
    printf("jumps: %d\n", jumps);
    last_day = 90;
    for (from_out = 0; from_out < 21; from_out += from_out < 4 ? 1 : 4) { long sum = 0, low = 1 << 30; for (int s = 0; s < 128; s++) { int d; const int was = (game_new(s), 0); const long w = play(s, 2, &d) - was; sum += w; if (w < low) low = w; } printf("30 days of trading %2d jumps out, from 10000 and some parts: worth %ld on average, %ld at worst\n", from_out, sum / 128, low); }
    return 0;
}
