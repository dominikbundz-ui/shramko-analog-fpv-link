// SPDX-License-Identifier: AGPL-3.0-or-later
/*
 * fastgain.h -- the fast, peak-driven receive-gain loop for issue #33, ported from tinkerglass.
 *
 * Ported from tinkerglass-mod-analog view/fastgain.h at commit 8f1d34b
 * (https://github.com/tinkerglass-org/tinkerglass-mod-analog, AGPL-3.0-or-later, Copyright (c) 2026 Zuim;
 * based on toolya -- https://toolya.dev and natartos, Copyright (c) 2026 grom-labs). Their NOTICE, with the
 * section 7(b) attribution term, is kept next to this file as NOTICE.tinkerglass and must travel with it.
 *
 * What it does (the tinkerglass rule): turn the gain DOWN as soon as the I/Q samples come near full scale, and UP
 * again only when the signal has been low for longer than a fade lasts. It reads the sample peak, so it sees the
 * clipped overload directly, and it tells a weak signal (low peak) from a clean strong one (high peak) -- the two
 * things the rho-only controller in agc.c cannot do (see README.md, "Status").
 *
 * What is different here, and why:
 *   - Our gain axis is rx_gain.py's index 0..13, 0 the LOWEST gain (release/v0.2/rx_gain.py, R25 table). Upstream
 *     counts 2 dB steps down from the highest gain. So "less gain" is index - k here.
 *   - Upstream's step is a known 2 dB, so one fixed FG_LOW gives the up step its hysteresis
 *     (FG_LOW x 2 dB x 1.9 dB of ripple < FG_HIGH). Our index-to-level map is NOT known (it may have a flat region
 *     and a 6 dB first step, demod/dsp/agc/README.md). So the step up is allowed only while the peak it would lead to
 *     stays under FG_HIGH with FG_RIPPLE of margin, from a per-index estimate of the step that starts conservative
 *     (FG_STEP0, 6 dB) and is learned from the peaks seen before and after each single-index change. A larger
 *     observation is taken at once, a smaller one only 1/8 at a time, so a too-big step can never repeat.
 *   - Upstream writes the radio chips itself and the change is in the samples two frames later (their measurement,
 *     2026-12-12). Ours goes through rx_gain.py (~210-225 register writes + read-back, not timed yet). So a change is
 *     PENDING until the caller confirms it with fastgain_applied(); nothing else is decided meanwhile, and a failed
 *     write puts the index back and waits FG_FAIL_N before deciding again (no flapping, as in agc.c).
 *
 * Units: samples at 15.36 MS/s. That is the rate of both projects (our PH_CHUNK_SAMPLES = 15360 is one 1 ms chunk,
 * demod/stream/stream_ph.h; upstream's FG_HIGH_N = 30000 is "2 ms"), so upstream's sample counts carry over as they are.
 * Peaks: the larger of |I| and |Q| on the int16 scale whose full scale is 2047 (demod/dsp/antsel/README.md); the
 * upstream thresholds are on the same 2048 scale.
 *
 * Freestanding C99, integer only, no libc, no libm, no float: it links where antsel and agc do.
 */
#ifndef FASTGAIN_H
#define FASTGAIN_H

#include <stdint.h>

/* Thresholds, on the 2048 full scale (upstream values, unchanged) */
#define FG_FULL      2047u      /* int16 full scale of our I/Q (antsel README) */
#define FG_TOP       1536u      /* -2.5 dB: down FG_DOWN indices at once */
#define FG_HIGH      1408u      /* -3.3 dB: for FG_HIGH_N samples in a row, one index down */
#define FG_VERY_LOW  224u       /* under this, two indices up at a time (when the learned steps allow it) */
/* Upstream measured that a signal far too strong, limited inside the radio chip before the converter, peaks
 * anywhere from 1600 up (2026-12-12, their goggles); FG_TOP is under that. NOT re-measured on our firmware. */

/* Times, in samples at 15.36 MS/s (upstream values, unchanged) */
#define FG_HIGH_N    30000u     /* 2 ms */
#define FG_WAIT_N    250000u    /* 16 ms low before the first step up: longer than a moving quad's fade */
#define FG_UP_N      30000u     /* then one step every 2 ms (each still waits for its write to land) */
/* Ours */
#define FG_SETTLE_N  15360u     /* 1 ms skipped after a change is confirmed: the chunk it fell in */
#define FG_FAIL_N    15360000u  /* 1 s without decisions after a failed write */

/* Steps, in indices of rx_gain.py */
#define FG_INDICES   14
#define FG_DOWN      3          /* at FG_TOP (upstream: 3 steps of 2 dB) */
#define FG_DOWN_HARD 6          /* and when more than 1 in FG_HARD components are at FG_TOP (upstream: 6 steps) */
#define FG_HARD      4

/* The up-step guard. Ratios are linear amplitude in Q8 (256 = 0 dB) */
#define FG_STEP0     512u       /* 6.0 dB: the first guess of every index step, the largest one any map gives */
#define FG_STEP_MIN  256u       /* 0 dB: a flat region */
#define FG_STEP_MAX  4096u      /* 24 dB */
#define FG_RIPPLE    319u       /* 1.9 dB: the level's own ripple (upstream: with 0.2 dB the gain went to and fro
                                   16 times a second on a still signal) */
#define FG_LEARN_MIN FG_VERY_LOW /* a step is learned only from peaks clear of the noise and */
                                /* under FG_TOP (not clipped, not limited) */

typedef struct {
    int32_t  index, min, max;   /* the index asked for, and its limits */
    int32_t  from;              /* the index before the pending change */
    int32_t  pending;           /* nonzero: asked for, not confirmed yet */
    uint32_t wait;              /* samples still to skip (after a change lands, or a failed write) */
    uint32_t high, low;         /* samples in a row */
    uint32_t before;            /* the peak that led to a single-index change, 0 if none to learn from */
    uint16_t step[FG_INDICES];  /* step[i]: index i -> i+1, linear amplitude ratio, Q8 */
} fastgain_t;

static inline void fastgain_init(fastgain_t *g, int32_t index, int32_t min, int32_t max)
{
    if (min < 0) min = 0;
    if (max > FG_INDICES - 1) max = FG_INDICES - 1;
    if (index < min) index = min;
    if (index > max) index = max;
    g->index = g->from = index; g->min = min; g->max = max;
    g->pending = 0; g->wait = 0u; g->high = g->low = 0u; g->before = 0u;
    for (int i = 0; i < FG_INDICES; i++) g->step[i] = (uint16_t)FG_STEP0;
}

/* The peak the next `k` indices up would give, from the learned steps (k = 1 or 2) */
static inline uint32_t fastgain_predict(const fastgain_t *g, uint32_t peak, int32_t k)
{
    uint32_t p = peak;
    for (int32_t i = 0; i < k; i++) {
        if (g->index + i >= g->max) return 0xffffffffu;
        p = (uint32_t)(((uint64_t)p * g->step[g->index + i] + 128u) >> 8);
    }
    return (uint32_t)(((uint64_t)p * FG_RIPPLE + 128u) >> 8);
}

/* With one antenna chosen of several: one that clips is not chosen, so without this the gain would stay where a
 * weak one needs it and the strong one would be shut out for good (upstream fastgain_peak) */
static inline uint32_t fastgain_peak(uint32_t peak, int over)
{
    return over && peak < FG_HIGH ? FG_HIGH : peak;
}

static inline void fastgain_learn(fastgain_t *g, uint32_t peak)
{
    const int32_t up = g->index > g->from;
    const int32_t i = up ? g->from : g->index;                 /* the step between i and i+1 */
    const uint32_t lo = up ? g->before : peak, hi = up ? peak : g->before;
    g->before = 0u;
    if (lo < FG_LEARN_MIN || hi >= FG_TOP || hi < lo) {
        /* a step up that clipped is at least this big: take hi/FG_TOP as a floor, never smaller */
        if (up && peak >= FG_TOP && g->step[i] < FG_STEP_MAX) {
            uint32_t r = lo ? (uint32_t)(((uint64_t)FG_TOP << 8) / lo) : FG_STEP_MAX;
            if (r > g->step[i]) g->step[i] = (uint16_t)(r > FG_STEP_MAX ? FG_STEP_MAX : r);
        }
        return;
    }
    uint32_t r = (uint32_t)(((uint64_t)hi << 8) / lo);
    if (r < FG_STEP_MIN) r = FG_STEP_MIN;
    if (r > FG_STEP_MAX) r = FG_STEP_MAX;
    if (r > g->step[i]) g->step[i] = (uint16_t)r;                    /* bigger: at once */
    else g->step[i] = (uint16_t)(g->step[i] - ((g->step[i] - r) >> 3)); /* smaller: 1/8 at a time */
}

/* One frame of n samples, all at the gain in force: its peak, and of `looked` components `full` at FG_TOP or more.
 * Returns the change asked for, in indices (negative: less gain), already in g->index; 0 when nothing changes. */
static inline int32_t fastgain_frame(fastgain_t *g, uint32_t n, uint32_t peak, uint32_t full, uint32_t looked)
{
    if (g->pending) return 0;                                   /* not in the samples yet */
    if (g->wait) { g->wait = g->wait > n ? g->wait - n : 0u; return 0; }
    if (g->before) fastgain_learn(g, peak);                     /* the first frame after a single-index change */

    int32_t by = 0;
    g->high = peak >= FG_HIGH ? g->high + n : 0u;
    g->low = fastgain_predict(g, peak, 1) < FG_HIGH ? g->low + n : 0u;
    if (peak >= FG_TOP) by = full * FG_HARD > looked ? -FG_DOWN_HARD : -FG_DOWN;
    else if (g->high >= FG_HIGH_N) by = -1;
    else if (g->low >= FG_WAIT_N + FG_UP_N) {
        by = peak < FG_VERY_LOW && fastgain_predict(g, peak, 2) < FG_HIGH ? 2 : 1;
        g->low = FG_WAIT_N;
    }
    if (g->index + by > g->max) by = g->max - g->index;
    if (g->index + by < g->min) by = g->min - g->index;
    if (by == 0) return 0;
    g->high = 0u;
    if (by < 0) g->low = 0u;
    g->from = g->index;
    g->index += by;
    g->pending = 1;
    g->before = (by == 1 || by == -1) && peak < FG_TOP ? peak : 0u;
    return by;
}

/* The caller's answer for the pending change: ok nonzero when rx_gain.py wrote and read it back. A failed write puts
 * the index back and holds it for FG_FAIL_N samples: it does not retry in a loop. */
static inline void fastgain_applied(fastgain_t *g, int ok)
{
    if (!g->pending) return;
    g->pending = 0;
    if (ok) { g->wait = FG_SETTLE_N; return; }
    g->index = g->from;
    g->before = 0u;
    g->high = g->low = 0u;
    g->wait = FG_FAIL_N;
}

/* The peak of one sampled step, to fold into a frame's peak: max(|I|, |Q|) */
static inline uint32_t fastgain_peak_step(uint32_t peak, int16_t i, int16_t q)
{
    const uint32_t a = (uint32_t)(i < 0 ? -(int32_t)i : i), b = (uint32_t)(q < 0 ? -(int32_t)q : q);
    const uint32_t m = a > b ? a : b;
    return m > peak ? m : peak;
}

#endif /* FASTGAIN_H */
