/* SPDX-License-Identifier: AGPL-3.0-or-later
 * test_fastgain.c -- host harness for fastgain.h (issue #33): does the ported tinkerglass gain loop hunt?
 *
 * Structure after tinkerglass-mod-analog test/fastgain_test.c at commit 8f1d34b (AGPL-3.0-or-later, see
 * NOTICE.tinkerglass): the loop is run frame by frame as the caller would run it, and a change reaches the samples
 * only after the actuator's delay. Here a frame is one of our 1 ms chunks (15360 samples, stream_ph.h), the gain axis
 * is rx_gain.py's index 0..13, and the three index-to-level maps are the hypotheses of sim_agc.py / test_agc.c
 * (linear 2 dB, flat region with a 6 dB first step, stepped). The actuator delay is unknown for rx_gain.py, so every
 * check runs at 2 ms (a write as fast as upstream's), 300 ms and 1000 ms.
 *
 * "Hunting" is counted three ways: changes in a steady (or rippling, or fading) signal after it has settled, which must
 * be zero; "A-B-A" -- a change back to the index the change before left, less than 1 s after it, which must be zero
 * everywhere except in the flight, where the signal itself goes back and forth, so there only an A-B-A on a level that
 * moved less than 3 dB in between counts; and "reversals" -- a change against the direction of the one before within 1 s, reported only: the
 * coarse-down, fine-up design (6 indices down at once, then 1 up) can overshoot once and come back part of the way.
 *
 * Build and run (from the repository root):
 *   cc -O2 -std=c99 -Wall -Wextra -o test_fastgain demod/dsp/agc/test_fastgain.c -lm && ./test_fastgain
 */
#define _DEFAULT_SOURCE
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "fastgain.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define N       15360u          /* samples a frame: one 1 ms chunk */
#define LOOKED  480u            /* components looked at: every 64th sample's I and Q */
#define CLIP    2032.0          /* a peak this high counts as clipped */

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  FAIL %s: ", #c); printf(__VA_ARGS__); puts(""); } } while (0)

/* the three maps of test_agc.c / sim_agc.py: dB added by index i over index 0 */
static double map_linear(int i) { return i * 2.0; }
static double map_flat(int i) { return i == 0 ? 0.0 : i <= 8 ? 6.0 + (i - 1) * 2.5 : 24.0; }
static double map_step(int i) { return i < 6 ? i * 1.5 : 9.0 + (i - 6) * 2.0; }
typedef double (*map_fn)(int);
static const map_fn MAPS[3] = { map_linear, map_flat, map_step };
static const char *MAP_NAME[3] = { "linear", "flat", "step" };
static const int DELAYS[3] = { 2, 300, 1000 };

static uint32_t rng = 12345u;
static double urand(void) { rng = rng * 1664525u + 1013904223u; return (rng >> 8) / 16777216.0; }

typedef struct {
    fastgain_t g;
    map_fn map;
    int delay;                  /* frames from a request to the samples */
    int at;                     /* the index in the samples */
    int wait;                   /* frames until the pending change lands */
    int fail_writes;            /* the next so many writes fail */
    double limit;               /* limited in the radio chip below full scale (0: no) */
    long frames, changes, clipped, under, flips, returns, still;
    double prev_x;                  /* the level at the change before */
    int last_dir; long last_at;
    int prev_index; long prev_at;   /* the index left by the change before, and when */
} loop_t;

static void begin(loop_t *l, map_fn map, int delay, int index)
{
    *l = (loop_t){ 0 };
    fastgain_init(&l->g, index, 0, 13);
    l->map = map; l->delay = delay; l->at = index; l->last_at = l->prev_at = -100000; l->prev_index = -1;
}

/* x: the signal in dB re full scale at index 0; noise: the receiver's noise, likewise (it grows with the gain) */
static void frame(loop_t *l, double x, double noise)
{
    const double up = l->map(l->at);
    double a = 2048.0 * pow(10, (x + up) / 20);
    if (l->limit && a > l->limit) a = l->limit;
    const double n = 2048.0 * pow(10, (noise + up) / 20) + 1.0;   /* + the converter's own ~1 LSB */
    const double top = a + 3.3 * n * (0.9 + 0.2 * urand());
    const uint32_t peak = top >= 2047.0 ? 2047u : (uint32_t)top;
    const double full = a > FG_TOP ? acos(FG_TOP / a) * 2 / M_PI : 0;
    l->frames++;
    if (top >= CLIP || (l->limit && a >= l->limit)) l->clipped++;
    if (a < 150 && l->at < l->g.max) l->under++;
    if (l->wait && --l->wait == 0) {
        const int ok = l->fail_writes ? (l->fail_writes--, 0) : 1;
        if (ok) l->at = l->g.index;
        fastgain_applied(&l->g, ok);
    }
    const int32_t by = fastgain_frame(&l->g, N, peak, (uint32_t)(full * LOOKED), LOOKED);
    if (by) {
        const int dir = by > 0 ? 1 : -1;
        if (l->last_dir && dir != l->last_dir && l->frames - l->last_at < 1000) l->flips++;
        /* hunting proper: back to the index the change before left, within 1 s (A -> B -> A) */
        if (l->g.index == l->prev_index && l->frames - l->prev_at < 1000) {
            l->returns++;
            if (fabs(x - l->prev_x) < 3.0) l->still++;      /* ... while the signal itself moved less than 3 dB */
        }
        l->prev_index = l->g.from; l->prev_at = l->frames; l->prev_x = x;
        l->last_dir = dir; l->last_at = l->frames;
        l->changes++;
#ifdef TRACE
        printf("    [%ld] x=%.1f peak=%u by=%d -> %d (at %d) step=%u\n", l->frames, x, peak, by, l->g.index, l->at, l->g.step[l->g.from < l->g.index ? l->g.from : l->g.index]);
#endif
        l->wait = l->delay;
        if (!l->wait) { l->at = l->g.index; fastgain_applied(&l->g, 1); }
    }
}
static void run(loop_t *l, double x, double noise, double ms) { for (long i = 0; i < (long)ms; i++) frame(l, x, noise); }

/* frame by frame, what each rule does (no actuator delay) */
static void rules(void)
{
    puts("rules");
    fastgain_t g;
    const unsigned high = (FG_HIGH_N + N - 1) / N, wait = (FG_WAIT_N + FG_UP_N + N - 1) / N;
#define START(i) fastgain_init(&g, i, 0, 13)
#define F(peak, full) fastgain_frame(&g, N, peak, full, LOOKED)
#define OK() fastgain_applied(&g, 1), F(0, 0)       /* confirm, and spend the settle chunk */
    START(10); CHECK(F(FG_TOP, 1) == -FG_DOWN && g.index == 7, "FG_DOWN at FG_TOP");
    CHECK(F(2047, LOOKED) == 0, "nothing while pending");
    OK(); CHECK(F(2047, LOOKED / FG_HARD) == -FG_DOWN, "a quarter of them there: still FG_DOWN");
    START(10); CHECK(F(2047, LOOKED / FG_HARD + 1) == -FG_DOWN_HARD && g.index == 4, "more: FG_DOWN_HARD");
    OK(); CHECK(F(2047, LOOKED) == -4 && g.index == 0, "never under min");
    START(10); for (unsigned i = 1; i < high; i++) CHECK(F(FG_TOP - 1, 0) == 0, "frame %u", i);
    CHECK(F(FG_HIGH, 0) == -1, "one index after FG_HIGH_N samples");
    OK(); CHECK(F(FG_HIGH - 1, 0) == 0 && F(FG_HIGH, 0) == 0, "only in a row");
    /* the up guard: with the 6 dB first guess, the peak must be under FG_HIGH / (2 x 1.245) = 565 */
    START(5); for (unsigned i = 1; i < wait; i++) CHECK(F(560, 0) == 0, "frame %u", i);
    CHECK(F(560, 0) == 1 && g.index == 6, "up after the wait");
    START(5); for (unsigned i = 0; i < 3 * wait; i++) CHECK(F(600, 0) == 0, "600 is too close for a 6 dB step, frame %u", i);
    START(5); for (unsigned i = 1; i < wait; i++) F(100, 0);
    CHECK(F(100, 0) == 2, "two indices when very low");
    START(13); for (unsigned i = 0; i < 3 * wait; i++) CHECK(F(10, 0) == 0, "never over max");
    /* learning: a step up seen to be 2 dB opens the window to 1408 / (1.259 x 1.245) = 898, as upstream's FG_LOW */
    START(5); for (unsigned i = 1; i < wait; i++) F(500, 0);
    CHECK(F(500, 0) == 1, "up"); OK(); fastgain_applied(&g, 1);
    g.wait = 0; F(630, 0);                         /* the first frame after it: 500 -> 630 is 2.0 dB */
    CHECK(g.step[5] < FG_STEP0 - 8, "a smaller step is learned 1/8 at a time (%u)", g.step[5]);
    for (int k = 0; k < 60; k++) { g.before = 500; g.from = 5; g.index = 6; F(630, 0); }
    /* 630 / 500 = 322.6 in Q8; the 1/8 decay stops within 7 of it (0.2 dB), on the safe (larger) side */
    CHECK(g.step[5] >= 322 && g.step[5] <= 330, "and settles on it (%u)", g.step[5]);
    g.before = 300; g.from = 5; g.index = 6; F(1200, 0);
    CHECK(g.step[5] >= 1020, "a bigger one at once (%u)", g.step[5]);
    /* a failed write puts the index back and holds */
    START(10); F(2047, LOOKED); fastgain_applied(&g, 0);
    CHECK(g.index == 10 && g.wait == FG_FAIL_N, "a failed write is undone and held");
    for (unsigned i = 0; i < FG_FAIL_N / N - 1; i++) CHECK(F(2047, LOOKED) == 0, "held, frame %u", i);
    F(2047, LOOKED); CHECK(F(2047, LOOKED) == -FG_DOWN_HARD, "then decides again");
    CHECK(FG_TOP < 1600 && FG_HIGH < FG_TOP && FG_VERY_LOW < FG_HIGH, "the limits");
#undef START
#undef F
#undef OK
}

static void report(const char *what, const loop_t *l)
{
    printf("  %-44s changes %4ld  reversals %ld  A-B-A %ld  clipped %5ld ms  low %5ld ms  index %d\n",
           what, l->changes, l->flips, l->returns, l->clipped, l->under, l->at);
}

static void signals(int m, int delay)
{
    printf("map %s, write delay %d ms\n", MAP_NAME[m], delay);
    const map_fn map = MAPS[m];
    const long settle = 20000 + 14L * delay;
    loop_t l;
    long worst = 0; double worst_x = 0;
    /* any steady level settles, and then nothing changes (booted at DJI's stock index 12) */
    for (double x = -80; x <= 20; x += 0.7) {
        begin(&l, map, delay, 12); run(&l, x, -62, settle);
        const long was = l.changes; l.clipped = 0; l.flips = 0;
        run(&l, x, -62, 10000);
        CHECK(l.changes == was, "%ld changes at a steady %.1f dB", l.changes - was, x);
        /* clipping is allowed only where even index 0 clips */
        CHECK(l.clipped == 0 || x + 3 > 0, "clips at a steady %.1f dB (index %d)", x, l.at);
        if (l.changes - was > worst) { worst = l.changes - was; worst_x = x; }
    }
    printf("  steady levels -80..+20 dB: at most %ld changes after settling (at %.1f dB)\n", worst, worst_x);
    /* a square ripple of 1.7 dB at 20 Hz, from the start (as upstream): at most one change in the 10 s after settling,
     * and never back and forth */
    long rip = 0;
    for (double x = -50; x <= 0; x += 0.3) {
        begin(&l, map, delay, 12);
        long k = 0;
        for (; k < settle; k++) frame(&l, x + 1.7 * (k / 25 % 2), -80);
        const long was = l.changes;
        for (; k < settle + 10000; k++) frame(&l, x + 1.7 * (k / 25 % 2), -80);
        CHECK(l.changes - was <= 1 && l.returns == 0, "%ld changes in 10 s of ripple at %.1f dB, %ld A-B-A",
              l.changes - was, x, l.returns);
        if (l.changes - was > rip) rip = l.changes - was;
    }
    printf("  1.7 dB ripple, 20 Hz, -50..0 dB: at most %ld change in 10 s\n", rip);
    /* fades 5 ms long, 20 dB deep, 20 a second: the gain stays, or the end of each would clip */
    begin(&l, map, delay, 12); run(&l, -20, -62, settle); l.changes = l.clipped = l.flips = l.under = 0;
    for (int k = 0; k < 200; k++) { run(&l, -40, -62, 5); run(&l, -20, -62, 45); }
    CHECK(l.changes == 0 && l.clipped == 0, "fades: %ld changes, clipped %ld ms", l.changes, l.clipped);
    report("fades 5 ms x 20 dB, 20/s, 10 s", &l);
    /* nothing but noise: up to the highest gain, not beyond */
    begin(&l, map, delay, 0); run(&l, -120, -75, settle);
    CHECK(l.at == 13 && l.returns == 0, "noise only: at %d, %ld A-B-A", l.at, l.returns);
    /* switched on close by at the highest gain: -6 dB re full scale at index 0 is 17-20 dB over it at index 13.
     * Two requests at most (13 -> 7 -> 1 at FG_DOWN_HARD), each clipping for the write's delay */
    begin(&l, map, delay, 13); run(&l, -120, -75, 100); l.clipped = 0; l.changes = 0;
    run(&l, -6, -75, 3000 + 4L * delay);
    CHECK(l.clipped <= 15 + 3L * delay && l.returns == 0, "switched on close: clipped %ld ms", l.clipped);
    report("switched on 17-20 dB too strong at index 13", &l);
    /* limited in the radio chip below full scale (upstream: peaks from 1600 up): under FG_HARD, so FG_DOWN at a time,
     * four requests (13 -> 10 -> 7 -> 4 -> 1) */
    begin(&l, map, delay, 13); run(&l, -120, -75, 100); l.clipped = 0; l.changes = 0;
    l.limit = 1650; run(&l, -6, -75, 3000 + 4L * delay);
    CHECK(l.clipped <= 25 + 5L * delay && l.returns == 0, "limited: %ld ms", l.clipped);
    report("the same, limited at 1650", &l);
    /* a quad coming close: 30 dB in 100 ms */
    begin(&l, map, delay, 12); run(&l, -45, -62, settle); l.clipped = 0; l.changes = 0; l.flips = 0;
    for (int i = 0; i < 100; i++) frame(&l, -45 + 30.0 * i / 100, -62);
    run(&l, -15, -62, 3000 + 4L * delay);
    CHECK(l.returns == 0, "approach: %ld A-B-A", l.returns);
    report("30 dB closer in 100 ms", &l);
    /* gone for good, 30 dB down: followed, without a flip */
    begin(&l, map, delay, 0); run(&l, -3, -62, settle); l.under = 0; l.changes = 0; l.flips = 0;
    run(&l, -33, -62, 3000 + 14L * delay);
    CHECK(l.returns == 0 && l.flips == 0, "receding: %ld reversals", l.flips);
    report("30 dB weaker", &l);
    /* writes failing: never more than one request per FG_FAIL_N, never off its limits */
    begin(&l, map, delay, 12); l.fail_writes = 1000000; run(&l, 0, -62, 10000);
    CHECK(l.changes <= 10000 / (FG_FAIL_N / N) + 1 && l.at == 12, "failing writes: %ld requests", l.changes);
    report("every write failing, 10 s", &l);
    /* random levels: never outside the limits */
    begin(&l, map, delay, 6);
    for (int i = 0; i < 100000; i++) {
        frame(&l, -80 + 100.0 * urand(), -62);
        if (l.g.index < 0 || l.g.index > 13) { CHECK(0, "at %d", l.g.index); break; }
    }
}

/* sim_agc.py's flight: 0.3 m -> 300 m -> 0.3 m in 60 s with a fast low pass. Not fitted to a measurement: the level is
 * put at -3 dB re full scale at index 0 and 0.3 m (v0.2's index 0 is clean at 0.3 m), falling 20 log10 d. */
static double flight_distance(double t)
{
    static const double W[][2] = { {0, .3}, {3, .3}, {5, 2}, {7, .4}, {9, 2}, {11, .3}, {26, 300}, {30, 300},
                                   {45, 5}, {60, .3} };
    const int n = (int)(sizeof W / sizeof W[0]);
    if (t <= 0) return W[0][1];
    for (int i = 0; i + 1 < n; i++)
        if (t <= W[i + 1][0]) {
            const double f = (t - W[i][0]) / (W[i + 1][0] - W[i][0]);
            return pow(10, log10(W[i][1]) + f * (log10(W[i + 1][1]) - log10(W[i][1])));
        }
    return W[n - 1][1];
}

static void flight(int m, int delay)
{
    loop_t l; begin(&l, MAPS[m], delay, 12);   /* cold start from DJI's stock index, close by: the worst case */
    for (long ms = 0; ms < 60000; ms++) frame(&l, -3 - 20 * log10(flight_distance(ms / 1000.0) / 0.3), -62);
    printf("  flight, %-6s map, write %4d ms: changes %3ld  reversals %ld  A-B-A %ld (on a still signal %ld)  clipped %5ld ms"
           "  low %5ld ms\n", MAP_NAME[m], delay, l.changes, l.flips, l.returns, l.still, l.clipped, l.under);
    /* the fast low pass moves the level 16 dB each way in 2 s, so following it can look like A-B-A: only an A-B-A on a
     * signal that moved less than 3 dB in between is hunting */
    CHECK(l.still == 0, "flight %s %d: %ld A-B-A on a still signal", MAP_NAME[m], delay, l.still);
}

int main(void)
{
    rules();
    for (int m = 0; m < 3; m++)
        for (int d = 0; d < 3; d++) signals(m, DELAYS[d]);
    puts("flight 0.3 m -> 300 m -> 0.3 m, 60 s");
    for (int m = 0; m < 3; m++)
        for (int d = 0; d < 3; d++) flight(m, DELAYS[d]);
    if (!fails) puts("ok");
    else printf("%d FAILED\n", fails);
    return fails != 0;
}
