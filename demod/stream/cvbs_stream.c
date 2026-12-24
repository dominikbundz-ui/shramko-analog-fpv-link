/*
 * cvbs_stream.c -- streaming NTSC/PAL luma decoder from FM phase increments (stream_ph.h payload), one callback per
 * active line as soon as the line's last needed sample has been fed. See cvbs_stream.h for the contract.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 * Part of shramko-analog-fpv-link (lane A, 2026-12-08). Clean-room. Ideas (no code copied):
 *   - free-running line counter + H flywheel on measured sync edges, coasting through noise: SDRangel ATV demod
 *     (processSample, 0.2 proportional correction), sigutils tvproc (su_tv_processor_do_hsync), SDR++ atv_decoder;
 *   - vertical sync decided per half line from window means (2.35-27.3/64 and 34.35-59.3/64 of a line): SDRangel
 *     processEOLClassic; field rhythm and "accept a new rhythm after disagreements": kepyur FieldRhythm (idea only);
 *   - level slicer from a histogram, TBC-style clamp, per-line click gate, 8 MHz boxcar, half-subcarrier notch and
 *     the field-parity rule: our own cvbs_snap.c, restructured for a stream.
 * TGFLY (decoder bit CVS_R7_TGFLY: tg_clamp, tg_edge, the TGFLY branch of v_event): the line and field flywheel of
 * tinkerglass-mod-analog, commit 8f1d34b8 (view/fm_cvbs_demod.c: h_window, p_clamp, sync_event, h_relock,
 * field_sync; SYNC.md; flywheel commits 72ff6b3, 83d0363), adapted to this decoder's per-line edge search: the
 * constants and rules are theirs, the code is restructured. Rev 2 (CVS_TG_REV 2, default; tg_own_edge, tg_in_vertical,
 * the calmer loop, the standard's period hold): the same file at v0.9.0, commit bae86d2 (rules of c48da07, 356da85). That file is under the MIT licence,
 * Copyright (c) 2026 LAP87 and contributors; its notice is in LICENSE.fm_cvbs_demod-MIT.txt next to this file.
 * The rest of tinkerglass is AGPL-3.0-or-later (NOTICE: tinkerglass, Copyright (c) 2026 Zuim); see THIRD_PARTY.md.
 *
 * Pipeline per sample (hot loop): click clamp (|code| > 2.6 rad holds the previous value), then prefix sums of the
 * clamped code and of the click flags into a ring. Every window mean below (sync boxcar, tip, porch, V half-lines,
 * video boxcar) is a difference of two prefix sums, so the per-sample cost is ~8 instructions.
 * Per line (events by absolute sample index, so the output does not depend on how the input is chunked):
 *   1. edge: search the falling sync edge within +-0.08 L of the PLL prediction, update the PLL;
 *   2. line: tip/porch levels, click count, causal median clamp, V detection on two half-line windows, row from the
 *      frame line counter, render 640 px (fixed point), callback.
 * Gaps: a jump of sample_index advances the PLL prediction and the line counter by whole lines; nothing is guessed.
 * A backwards jump, or a forward jump longer than CVS_RESTART_FRAMES frames (a garbage index costs no more than a
 * real gap), is a full restart at O(1) cost. All positions are relative to st->base (the sample_index at the start
 * or the last restart), so a free-running 64-bit sample_index loses no precision in the double-valued positions.
 * Freestanding: no libc, no libm, no malloc.
 */
#include "cvbs_stream.h"

#ifndef CVS_JUMP
#define CVS_JUMP 0           /* click jump rule: 0 off, 1 hold + count as click, 2 hold only */
#endif
#ifndef CVS_JUMP_RAD
#define CVS_JUMP_RAD 1.9     /* jump rule threshold, rad per sample step */
#endif
#define CVS_HOLD_MAX 3       /* longest run of held samples the jump rule may cause */
#ifndef CVS_RELOCK_LREF
#define CVS_RELOCK_LREF 1             /* re-lock projection with the L saved at the last confident line (0 = PLL's current L) */
#endif
#define CVS_STD_LINES 64     /* confident lines whose mean L confirms or switches the standard (r4 F1) */
#ifndef CVS_D2_NOTCH
#define CVS_D2_NOTCH 0       /* r4: 1 = notch at the subcarrier alias when fsc > fs/2 (D2); measured, not kept */
#endif
#ifndef CVS_HOLE_V2
#define CVS_HOLE_V2 1        /* r4 F5: 1 = a record hole no longer lets the next disagreeing V re-phase at once */
#endif
#ifndef CVS_EDGE_AFTER_GAP
#define CVS_EDGE_AFTER_GAP 0 /* r4: 1 = search the first edge whose prediction is in the new data (window clipped) */
#endif
#ifndef CVS_LOCKED_FIELD_H
#define CVS_LOCKED_FIELD_H 20  /* r5 A1: measured H edges that make a field a locked field */
#endif
/* r5 A2 (T1 click trial), bits: 1 = median3 despiker on the clamped codes (a sample further than CVS_DESPIKE_RAD from
   the median of itself and its two neighbours is replaced by that median; idea: AnalG3N, MIT, own code); 2 = the hold
   window follows the levels, [tip - m, white + m] inside the fixed +-2.6 rad (idea: C5VRX D32-R2 asymmetric window,
   own code). 0 = the fixed symmetric rule only. */
#ifndef CVS_CLICK
#define CVS_CLICK 0
#endif
#ifndef CVS_DESPIKE_RAD
#define CVS_DESPIKE_RAD 1.45 /* 59 codes at 127 per pi (49 / 73 = 1.2 / 1.8 rad) */
#endif
#ifndef CVS_WIN_M_RAD
#define CVS_WIN_M_RAD 0.3
#endif
/* r5 A3 (T2): after CVS_STD_LINES confident lines since the lock the H PLL uses the finer gains (triversity's e/8 once
   the line lock is full); every (re)lock starts again with pll_a / pll_b */
#ifndef CVS_PLL_ADAPT
#define CVS_PLL_ADAPT 1      /* kept (r5): t_a0c B edge residual 0.42 -> 0.32 samples, fades re-lock faster */
#endif
#ifndef CVS_PLL_A2
#define CVS_PLL_A2 0.125
#endif
#ifndef CVS_PLL_B2
#define CVS_PLL_B2 0.01      /* 0.02 measured: t_a0c B 0.40 only (-5 %) */
#endif

/* TGFLY constants: tinkerglass-mod-analog 8f1d34b view/fm_cvbs_demod.c (CVBS_H_WIN_US, CVBS_H_ALPHA, CVBS_H_BETA,
   CVBS_H_CAND, CVBS_H_GAP, CVBS_H_PPM, CVBS_H_LOST, CVBS_V_CAND), same values */
#ifndef CVS_TG_WIN_US
#define CVS_TG_WIN_US 1.0    /* window either side of the predicted line start, us */
#endif
#ifndef CVS_TG_ALPHA
#define CVS_TG_ALPHA  0.15   /* share of a line sync's timing error taken into the line start */
#endif
#ifndef CVS_TG_BETA
#define CVS_TG_BETA   0.01   /* ... and into the line period (falls with the lines since the lock, floor 1/16) */
#endif
#ifndef CVS_TG_CAND
#define CVS_TG_CAND   6      /* sync-wide pulses that agree on another line phase before it is taken */
#endif
#ifndef CVS_TG_GAP
#define CVS_TG_GAP    3      /* ... with at most this many lines from one to the next */
#endif
#ifndef CVS_TG_PPM
#define CVS_TG_PPM    250.0  /* the line period never strays further from the nearer standard's */
#endif
#ifndef CVS_TG_LOST
#define CVS_TG_LOST   2000   /* lines in a row with hardly a sync in the window (0.13 s) before the lock is given up */
#endif
#ifndef CVS_TG_VCAND
#define CVS_TG_VCAND  3      /* field syncs in a row at another phase before it is taken (one fewer when tg_q > 0.8) */
#endif
/* TGFLY rev 2: tinkerglass v0.9.0 (bae86d2; the rules from c48da07 "follow line syncs more calmly, and time them by
   their own line's levels" and 356da85 "keep the line period of the detected standard after noise"): CVBS_H_ALPHA,
   CVBS_H_BETA, CVBS_H_FAST(_ALPHA/_BETA), CVBS_STD_HOLD, EDGE_NEAR/PORCH/TIP/MOST, in_vertical, same values.
   CVS_TG_REV 1 = the 8f1d34b rules (kept to measure the difference). */
#ifndef CVS_TG_REV
#define CVS_TG_REV 2
#endif
#ifndef CVS_TG_ALPHA2
#define CVS_TG_ALPHA2 0.0625 /* rev 2, locked: share of a line sync's timing error taken into the line start */
#endif
#ifndef CVS_TG_BETA2
#define CVS_TG_BETA2  0.004  /* ... and into the line period */
#endif
#ifndef CVS_TG_FAST
#define CVS_TG_FAST   64     /* line syncs after a lock that keep CVS_TG_ALPHA / CVS_TG_BETA: the period is still rough */
#endif
#ifndef CVS_TG_STD_HOLD
#define CVS_TG_STD_HOLD 8000 /* lines (0.5 s) after a long lock that the detected standard's line period is kept */
#endif
#ifndef CVS_TG_OWN
#define CVS_TG_OWN 1         /* rev 2: time a line sync's edge from its own line's levels (0 = the slicer's crossing) */
#endif
#ifndef CVS_TG_VERT
#define CVS_TG_VERT 1        /* rev 2: the vertical interval's pulses move nothing once the field phase is known */
#endif
#define CVS_TG_EDGE_NEAR  6     /* samples at 15.36 MS/s (scaled with the rate): the area's half width, */
#define CVS_TG_EDGE_PORCH 18    /* how far back the front porch is averaged, */
#define CVS_TG_EDGE_TIP   32    /* and how far on the sync tip (2.1 us) */
#ifndef CVS_TG_EDGE_PASSES
#define CVS_TG_EDGE_PASSES 2    /* ours: area passes (1 = tinkerglass's single area around the slicer's edge) */
#endif
#ifndef CVS_TG_EDGE_MOST
#define CVS_TG_EDGE_MOST 10.0   /* ours: further from the slicer's edge than this, it is a click or no line sync (tinkerglass: 5; our slicer follows the level later) */
#endif

uint64_t (*cvbs_stream_clock_ns)(void) = 0;
uint32_t cvbs_stream_r7 = 0;   /* round 7 robustness bits (CVS_R7_*, cvbs_stream_impl.h), read at init / restart */

#define MODE_HIST   0
#define MODE_SLICE  1
#define MODE_TRACK  2
#define EV_EDGE     0
#define EV_LINE     1
#define ACQ_HIST_N  16384u   /* samples in the start-up level histogram (~1 ms) */
#define ACQ_RUN     6        /* consecutive nominal H spacings to lock */
#define MISS_UNLOCK 16       /* consecutive missing H edges before re-acquisition */
#define LINE_CLICKS_MAX 3
#define V_RUN       4        /* broad half-lines in a row that make a V sync (NTSC has 6, PAL 5) */

static inline int64_t ifl(double x) { int64_t i = (int64_t)x; return i - (int64_t)(x < (double)i); }
static inline int32_t iround(double x) { return (int32_t)(x >= 0.0 ? x + 0.5 : x - 0.5); }
static inline double dabs(double x) { return x < 0.0 ? -x : x; }

static void cvs_zero(void *p, uint32_t n)
{
    volatile uint8_t *b = (volatile uint8_t *)p;   /* volatile: never turned into a memset call */
    for (uint32_t i = 0; i < n; i++) b[i] = 0;
}

static inline uint32_t PRE(const cvbs_stream_t *st, uint64_t i) { return st->pre[i & CVS_MASK]; }
/* sum of the clamped codes over [a, b) */
static inline int32_t wsum(const cvbs_stream_t *st, uint64_t a, uint64_t b) { return (int32_t)(PRE(st, b - 1u) - PRE(st, a - 1u)); }
static inline int32_t wclk(const cvbs_stream_t *st, uint64_t a, uint64_t b)
{
    return (int32_t)(uint16_t)(st->cpre[(b - 1u) & CVS_MASK] - st->cpre[(a - 1u) & CVS_MASK]);
}
/* centred ~1 us box sum at k: codes [k-hb, k-hb+W) (same window as cvbs_snap's boxcar) */
static inline int32_t Sbox(const cvbs_stream_t *st, uint64_t k)
{
    return (int32_t)(PRE(st, k + (uint64_t)(st->W - st->hb - 1)) - PRE(st, k - (uint64_t)st->hb - 1u));
}

static float median_small(float *a, int n)
{
    for (int i = 1; i < n; i++) {
        float t = a[i];
        int j = i;
        while (j > 0 && a[j - 1] > t) { a[j] = a[j - 1]; j--; }
        a[j] = t;
    }
    return a[n / 2];
}

static void set_std(cvbs_stream_t *st, int pal)
{
    const double us = st->us, fs = (double)st->fs_hz;
    st->is_pal = pal;
    st->NL = pal ? 625 : 525;
    st->first_active = pal ? 22 : 17;
    st->out_h = pal ? 288 : 240;
    st->Lnom = pal ? st->Ln_pal : st->Ln_ntsc;
    st->act0 = (pal ? 10.5 : 9.5) * us;
    st->actd = (pal ? 52.0 : 52.6) * us;
    /* r4: CVS_D2_NOTCH 1 puts the notch on the subcarrier as sampled (PAL 4.43 MHz aliases to 3.246 MHz at
       7.68 MS/s, ABS8-D2). Measured (stream/laneA/test_d2_notch.c) and not kept: the residue is set by the lerp-based
       notch itself (full rate, notch exactly at fsc, still leaves ~10 codes rms per volt of chroma), so the alias
       notch cuts it only 2-14 % while the 2 MHz luma response drops 41 %. */
    const double fsc = pal ? 4433618.75 : 3579545.45;
    double fa = CVS_D2_NOTCH ? dabs(fsc - fs * (double)(int64_t)(fsc / fs + 0.5)) : fsc;
    if (fa < 0.01 * fs) fa = fsc;
    st->half = 0.5 * fs / fa;
    st->step = st->actd / (double)CVBS_STREAM_W;
    st->step_q = iround(st->step * 65536.0);
    st->half_q = iround(st->half * 65536.0);
    st->ce = (int32_t)(st->act0 + st->actd + st->half) + 2;
    st->span = (int32_t)(st->act0 + 639.0 * st->step + 2.0 * st->half) - (int32_t)(st->act0 - st->half) + 6;
    if (st->span > CVS_SPAN_MAX) st->span = CVS_SPAN_MAX;
}

/* line-geometry offsets that depend on the current L */
static void set_line_offsets(cvbs_stream_t *st)
{
    const double L = st->L;
    st->va0 = (int32_t)(2.35 / 64.0 * L);
    st->va1 = (int32_t)(27.3 / 64.0 * L);
    st->vb0 = (int32_t)(34.35 / 64.0 * L);
    st->vb1 = (int32_t)(59.3 / 64.0 * L);
    st->R = 0.08 * L;
    /* last sample index (relative to floor(edge)) that the line event reads, +1 */
    int32_t r_render = (int32_t)(st->act0 - st->half) + st->span + (st->vlen - st->vh - 1) + 1;
    int32_t t = r_render;
    if (st->ce > t) t = st->ce;
    if (st->vb1 > t) t = st->vb1;
    if (st->o_por1 > t) t = st->o_por1;
    st->tr = t + 1;
}

/* start a new level-histogram window at sample k (used in MODE_HIST and, rolling, in MODE_SLICE) */
static void hist_reset(cvbs_stream_t *st, uint64_t k)
{
    cvs_zero(st->hist, sizeof(st->hist));
    st->hist_cnt = 0;
    st->hist_end = k + ACQ_HIST_N;
}

/* slicer level from the window histogram: 30 % of the way from the sync tip (1.5 % point) to the median */
static float hist_thr(const cvbs_stream_t *st)
{
    uint32_t ta = (uint32_t)((double)st->hist_cnt * 0.015), tb = st->hist_cnt / 2u, acc = 0;
    int ia = -1, ib = 255;
    for (int i = 0; i < 256; i++) {
        acc += st->hist[i];
        if (ia < 0 && acc > ta) ia = i;
        if (acc > tb) { ib = i; break; }
    }
    if (ia < 0) ia = 0;
    double tip = (double)ia - 127.5, med = (double)ib - 127.5;
    return (float)(tip + 0.3 * (med - tip));
}

/* the acquisition scan starts over at valid_from (run state only; the level window is not touched) */
static void acq_rewind(cvbs_stream_t *st)
{
    st->acq_k = st->acq_k0 = st->valid_from + (uint64_t)st->hb + 1u;
    st->sl_below = 0;
    st->acq_run = 0;
    st->acq_have_prev = 0;
}

static void acq_restart(cvbs_stream_t *st, int keep_thr)
{
    acq_rewind(st);
    st->mode = keep_thr ? MODE_SLICE : MODE_HIST;
    hist_reset(st, st->acq_k);
}

static void base_init(cvbs_stream_t *st, uint32_t fs_hz, cvbs_line_fn cb, void *ctx, int32_t click_thr,
                      int32_t jump_thr, double pll_a, double pll_b)
{
    cvs_zero(st, (uint32_t)sizeof(*st));
    if (fs_hz == 0u) fs_hz = 15360000u;
    st->cb = cb;
    st->ctx = ctx;
    st->fs_hz = fs_hz;
    st->click_thr = click_thr;
    st->jump_thr = jump_thr;
    st->pll_a = pll_a;
    st->pll_b = pll_b;
    st->us = (double)fs_hz * 1.0e-6;
    st->W = iround(st->us);
    if (st->W < 2) st->W = 2;
    st->hb = st->W / 2;
    st->vlen = iround((double)fs_hz / 8.0e6);
    if (st->vlen < 1) st->vlen = 1;
    st->vh = st->vlen / 2;
    st->Ln_ntsc = (double)fs_hz / 15734.2657;
    st->Ln_pal = (double)fs_hz / 15625.0;
    st->o_tip0 = (int32_t)(1.0 * st->us);
    st->o_tip1 = (int32_t)(3.5 * st->us);
    st->o_por0 = (int32_t)(5.6 * st->us);
    st->o_por1 = (int32_t)(8.6 * st->us);
    st->wH0 = (int32_t)(3.5 * st->us);
    st->wH1 = (int32_t)(6.5 * st->us) + 1;
    set_std(st, 0);
    st->L = st->Lnom;
    set_line_offsets(st);
    st->lag_min = (int64_t)1 << 62;
    st->lag_max = -((int64_t)1 << 62);
    st->v_seen_fidx = st->last_fidx = st->chk_fidx = -1;
    st->thr_jump = 1;
    st->lf_fidx = -1;
    st->r7 = cvbs_stream_r7;
    if (st->r7 & CVS_R7_FLY) st->r7 |= CVS_R7_VPAT;   /* r8: flywheel H only together with VPAT */
    st->clp_ok = 0;
}

/* click-rule scale (r5): despiker gate, window margin; the window starts as the fixed rule */
static void set_click_cfg(cvbs_stream_t *st, int32_t cpp)
{
    st->cpp = cpp;
    st->ds_gate = iround(CVS_DESPIKE_RAD * (double)cpp / 3.14159265358979);
    st->win_m = iround(CVS_WIN_M_RAD * (double)cpp / 3.14159265358979);
    st->win_lo = -st->click_thr;
    st->win_hi = st->click_thr;
}

void cvbs_stream_init(cvbs_stream_t *st, uint32_t fs_hz, cvbs_line_fn cb, void *ctx)
{
    base_init(st, fs_hz, cb, ctx, 105 /* 2.6 rad at 127 codes per pi */,
              (int32_t)(CVS_JUMP_RAD * 127.0 / 3.14159265358979 + 0.5), 0.25, 0.02);
    set_click_cfg(st, 127);
}

void cvbs_stream_set_codes_per_pi(cvbs_stream_t *st, uint32_t codes_per_pi)
{
    int32_t t = iround(2.6 * (double)codes_per_pi / 3.14159265358979);
    st->click_thr = t > 126 ? 126 : t;
    st->jump_thr = iround(CVS_JUMP_RAD * (double)codes_per_pi / 3.14159265358979);
    set_click_cfg(st, (int32_t)codes_per_pi);
}

void cvbs_stream_lane_switch(cvbs_stream_t *st)
{
    /* another antenna has another discriminator scale: forget the level history, keep H/V lock */
    st->lv_n = st->lv_i = 0;
    st->sg_valid = st->sg_n = 0;
    st->thr_jump = 1;
    st->win_lo = -st->click_thr;
    st->win_hi = st->click_thr;
}

/* ---------------- hot loop ---------------- */
static void hot(cvbs_stream_t *st, const int8_t *ph, uint32_t n)
{
    uint32_t P = st->P;
    uint32_t C = st->C;
    int32_t last = st->last;
    const int32_t ct = st->click_thr;
    uint32_t r = (uint32_t)st->pos & CVS_MASK;
    uint32_t *pre = st->pre;
    uint16_t *cpre = st->cpre;
#if CVS_JUMP
    /* jump rule: a step of more than jump_thr from the held value is a click too (a 2-sample click on bright video,
       +pi on +1.3 rad, wraps to -1.84 rad and passes the |code| rule); at most CVS_HOLD_MAX samples in a row, so a
       real step is never held for long */
    const int32_t jt = st->jump_thr;
    int32_t run = st->hold_run;
#endif
#if CVS_CLICK & 2
    const int32_t wlo = st->win_lo, whi = st->win_hi;   /* set per line from the levels (do_line) */
    (void)ct;
#endif
#if CVS_CLICK & 1
    /* despiker: sample i decides sample i-1 (median of i-2, i-1, i) and corrects its prefix sum in place. No event
       reads the newest sample (edge and line events end >= 2 samples before ev_at, acq_scan stops 1 early), so the
       correction never changes data an event has used: the output stays independent of the chunking. */
    const int32_t g = st->ds_gate;
    int32_t p2 = st->last2;
    uint32_t nv = st->ds_n;
#endif
    for (uint32_t i = 0; i < n; i++) {
        int32_t c = ph[i];
#if CVS_CLICK & 2
        int32_t cl = (c > whi) | (c < wlo);
#else
        int32_t cl = (c > ct) | (c < -ct);
#endif
#if CVS_CLICK & 1
        int32_t v = cl ? last : c;
        if (nv >= 2u) {
            int32_t mx = p2 > v ? p2 : v, mn = p2 < v ? p2 : v;
            int32_t med = last > mx ? mx : (last < mn ? mn : last);
            int32_t dd = last - med;
            if (dd > g || dd < -g) {
                P += (uint32_t)(med - last);
                pre[(r - 1u) & CVS_MASK] = P;
                if (cl) v = med;
                last = med;
                st->s_despiked++;
            }
        } else {
            nv++;
        }
        p2 = last;
#elif CVS_JUMP
        int32_t d = c - last;
        int32_t hj = ((d > jt) | (d < -jt)) & (run < CVS_HOLD_MAX);
        int32_t v = (cl | hj) ? last : c;
        run = (cl | hj) ? run + 1 : 0;
#if CVS_JUMP == 1
        cl |= hj;
#endif
#else
        int32_t v = cl ? last : c;
#endif
        last = v;
        P += (uint32_t)v;
        C += (uint32_t)cl;
        pre[r] = P;
        cpre[r] = (uint16_t)C;
        r = (r + 1u) & CVS_MASK;
    }
    st->P = P;
    st->C = (uint16_t)C;
    st->last = last;
#if CVS_JUMP
    st->hold_run = run;
#endif
#if CVS_CLICK & 1
    st->last2 = p2;
    st->ds_n = nv;
#endif
    st->pos += n;
}

/* ---------------- tracking ---------------- */
#ifndef CVS_GAPW_R
#define CVS_GAPW_R 0.42      /* bars lane: CVS_R7_GAPW window after a hole, in lines (half-line pulses lie at 0.5) */
#endif
static void sched_edge(cvbs_stream_t *st)
{
    /* the search reads S(k) for k <= E+R and the 1.5 us confirmation, S needs W-hb-1 samples ahead
       (GAPW: the first edge after a hole searches +-CVS_GAPW_R L, so it waits for that much data) */
    const double R = ((st->r7 & CVS_R7_GAPW) && st->after_gap == 3) ? CVS_GAPW_R * st->L : st->R;
    double last = st->E + R + 1.5 * st->us + 1.0;
    /* TGFLY: the candidate search covers the whole line (+-L/2) and measures each pulse's width (up to 7 us). The
       line event (e_fit + tr, tr ~ the whole line) still comes later, so this costs no latency. */
    if ((st->r7 & CVS_R7_TGFLY) && !(R > st->R)) last = st->E + 0.5 * st->L + 8.5 * st->us + 1.0;
    st->ev_kind = EV_EDGE;
    st->ev_at = (uint64_t)(ifl(last) + (int64_t)(st->W - st->hb) + 2);
}

static int pal_of_L(const cvbs_stream_t *st, double L)
{
    return dabs((double)st->fs_hz / L - 15625.0) < dabs((double)st->fs_hz / L - 15734.2657);
}

static double tg_clamp(const cvbs_stream_t *st, double L, double at)
{
    /* tinkerglass p_clamp: within CVS_TG_PPM of the nearer standard's line period; rev 2: of the detected standard's
       for CVS_TG_STD_HOLD lines after a long lock on it (pulses found in noise are often nearer the other's). Not for
       ever: a camera of the other standard is detected only once locked to its own period. */
#if CVS_TG_REV >= 2
    const int hold = at < st->tg_hold_until;
#else
    const int hold = 0;
    (void)at;
#endif
    const double nom = hold ? st->Lnom : (pal_of_L(st, L) ? st->Ln_pal : st->Ln_ntsc), e = nom * CVS_TG_PPM * 1.0e-6;
    return L < nom - e ? nom - e : (L > nom + e ? nom + e : L);
}

static void enter_track(cvbs_stream_t *st, double edge, double L)
{
    if (st->r7 & CVS_R7_TGFLY) {
        L = tg_clamp(st, L, edge);
        st->tg_q = 1.0f;
        st->tg_low = 0;
        st->tg_lines = 0;
        st->tg_cand = 0;
    }
    int pal = pal_of_L(st, L), same = 0;
    int64_t n = 0;
    if (st->have_ref) {
        /* re-lock: project the line counter with the line length saved at the last confident line (L_ref, r4 F3:
           the PLL's current L has been pushed off by false edges in the fade that lost H, and the 6-line
           acquisition L is ~1e-4 off, a line of error after 0.5 s). If the new edge is not in line phase with the
           projection, the time base is another one (new source, or drifted too far): drop the V phase. */
        const int settled = st->ls_n >= 2048;
        const double age = edge - st->e_ref;
        const double Lp = settled ? st->L_slow : (CVS_RELOCK_LREF ? st->L_ref : st->L), q = age / Lp;
        n = ifl(q + 0.5);                               /* int64: a long loss of lock must not overflow */
        const double dev = dabs(q - (double)n) * Lp, tol = 8.0 + (settled ? 2.0e-6 : 2.0e-5) * age;
        /* tol >= L/4: the projection is too old to tell one line phase from another, so it proves nothing */
        same = !(dev > tol || tol >= 0.25 * Lp);
    }
    /* same time base and a standard confirmed by the tracked L (r4 F1): the same source, so the 6-line estimate
       (noisy after a fade) must not flip the standard */
    if (same && st->std_ok) pal = st->is_pal;
    st->std_ok &= same;
    if (pal != st->is_pal) { set_std(st, pal); st->v_locked = 0; }
    if (st->have_ref) {
        st->ln_abs = st->ln_ref + n;
        if (!same && st->v_locked) { st->v_locked = 0; st->s_vdrop++; }
        /* r7 VPAT: the re-lock is in line phase with the projection, so the V rhythm still holds: the next single
           disagreeing V must not re-phase it as after a real hole */
        if (same && (st->r7 & CVS_R7_VPAT)) st->gap_since_v = 0;
    }
    if (st->have_unlock) {
        const double d = (edge - st->unlock_e) / L;
        if (d > 0.0) st->s_acq_lines += (uint64_t)d;
        st->have_unlock = 0;
    }
    st->v_pend = 0;
    if (!same) st->L_ref = L;
    st->std_n = 0;
    st->L = st->L_slow = L;
    st->ls_n = 0;
    set_line_offsets(st);
    st->E = st->e_fit = edge;
    st->e_ref = edge;
    st->ln_ref = st->ln_abs;
    st->have_ref = 1;
    st->edge_found = 1;
    st->misses = 0;
    st->n_since = 1;
    st->big_err = 0;
    st->mode = MODE_TRACK;
    st->ev_kind = EV_LINE;
    st->ev_at = (uint64_t)(ifl(edge) + st->tr);
    st->vrun = 0;
    st->v_armed = 0;
    /* (re)lock: the levels may belong to another source or carrier offset now, so the clamp history and the
       tracking threshold start over from this lock's slicer level (same state as at the first lock) */
    st->lv_n = st->lv_i = 0;
    st->sg_valid = st->sg_n = 0;
    st->thr_jump = 1;
    st->win_lo = -st->click_thr;             /* r5: the click window follows this lock's levels again */
    st->win_hi = st->click_thr;
    st->good_run = 0;
    st->s_hlocks++;
}

/* the confirmed falling sync edge (the box sum still below the slicer 1.5 us later) nearest to `at`, searched over
   (a, b]. wmin > 0: only pulses whose box sum stays below the slicer for wmin..wmax samples (sync-wide pulses), and
   none within `excl` of E (TGFLY candidates). */
static int edge_near(const cvbs_stream_t *st, double a, double b, double at, double wmin, double wmax, double excl,
                     double *out)
{
    int64_t klo = ifl(a) + 1, khi = ifl(b) + 1;
    int64_t kmin = (int64_t)(st->valid_from + (uint64_t)st->hb) + 1;
    if (klo < kmin) klo = kmin;
    const int32_t thrS = st->thrS;
    const double conf = 1.5 * st->us;
    double best = 0.0, bd = 1.0e30;
    int found = 0;
    int32_t sp = Sbox(st, (uint64_t)(klo - 1));
    for (int64_t k = klo; k <= khi; k++) {
        int32_t s = Sbox(st, (uint64_t)k);
        if (sp >= thrS && s < thrS) {
            double e = (double)(k - 1) + (double)(sp - thrS) / (double)(sp - s);
            const double d = dabs(e - at);
            if (d < bd && Sbox(st, (uint64_t)ifl(e + conf + 0.5)) < thrS) {
                int ok = 1;
                if (wmin > 0.0) {                 /* only for an edge nearer than the best so far */
                    ok = dabs(e - st->E) > excl;
                    int64_t j = ifl(e) + 1, jend = ifl(e + wmax) + 2;
                    while (ok && j < jend && Sbox(st, (uint64_t)j) < thrS) j++;
                    const double w = (double)j - e;
                    ok = ok && w >= wmin && w <= wmax;
                }
                if (ok) { bd = d; best = e; found = 1; }
            }
        }
        sp = s;
    }
    *out = best;
    return found;
}

/* H lost: re-acquire from E; the line counter is re-projected from e_ref on re-lock */
static void h_lose(cvbs_stream_t *st, double E)
{
    st->coast_conf = 0;
    st->mode = MODE_SLICE;
    st->acq_k = st->acq_k0 = (uint64_t)ifl(E);
    if (st->acq_k < st->valid_from + (uint64_t)st->hb + 1u) st->acq_k = st->acq_k0 = st->valid_from + (uint64_t)st->hb + 1u;
    st->sl_below = 0;
    st->acq_run = 0;
    st->acq_have_prev = 0;
    st->vrun = 0;
    st->gap_since_v = 1;              /* the time base was lost: the next V may set a new V phase */
    hist_reset(st, st->acq_k);        /* the slicer level is measured again (rolling window) */
}

#if CVS_TG_REV >= 2
/* TGFLY rev 2 (tinkerglass c48da07, own_edge): a line sync's falling edge from the line's own levels. The slicer's
   crossing (the 1 us box mean against a threshold that follows the 9-line median, then 1/64 per line) moves with two
   things that are no timing: the level, which an AC-coupled camera swings within every field while the threshold
   follows lines late, and the picture's right edge, which the box smears over the front porch. Here: the front porch
   averaged from CVS_TG_EDGE_PORCH to CVS_TG_EDGE_NEAR samples before the slicer's edge, the tip from CVS_TG_EDGE_NEAR to
   CVS_TG_EDGE_TIP after it, and the area of the samples in between: a step from porch to tip at x leaves exactly
   (x - first sample's start) * (porch - tip) above the tip level. Falls back to the slicer's edge when the samples are
   not all there, the step is not a sane sync height, or the result is further than CVS_TG_EDGE_MOST from it. */
static double tg_own_edge(cvbs_stream_t *st, double e)
{
    if (!st->sg_valid) return e;
    const double u = (double)st->fs_hz / 15.36e6;
    const int near = (int)(CVS_TG_EDGE_NEAR * u + 0.5), before = (int)(CVS_TG_EDGE_PORCH * u + 0.5),
              after = (int)(CVS_TG_EDGE_TIP * u + 0.5);
    /* the box mean Sbox(k) is centred on k + cofs (0 for an odd box width) */
    const double cofs = 0.5 * (double)(st->W - 1) - (double)st->hb;
    double at = e;
    /* the area holds the step only when it lies within +-near of the centre: our slicer's threshold follows the level
       later than tinkerglass's, so its crossing can be further off; then the area is taken again around the first
       result (CVS_TG_EDGE_PASSES) */
    for (int pass = 0; pass < CVS_TG_EDGE_PASSES; pass++) {
        const int64_t c = ifl(at + cofs + 0.5);
        if (near < 3 || c - before < (int64_t)st->valid_from + 1 || c + after > (int64_t)st->pos) return e;
        const uint64_t cu = (uint64_t)c;
        const double porch = (double)wsum(st, cu - (uint64_t)before, cu - (uint64_t)near) / (double)(before - near);
        const double lo = (double)wsum(st, cu + (uint64_t)near, cu + (uint64_t)after) / (double)(after - near);
        const double area = (double)wsum(st, cu - (uint64_t)near, cu + (uint64_t)near), h = porch - lo;
        if (h <= 0.0 || h < 0.5 * (double)st->sync_glob || h > 1.5 * (double)st->sync_glob) return e;
        /* sample i covers i - 1/2 .. i + 1/2 */
        const double x = (double)(c - near) - 0.5 + (area - 2.0 * (double)near * lo) / h - cofs;
        const int inside = dabs(x + cofs - (double)c) <= 0.5 * (double)near;
        at = x;
        if (inside) break;
    }
    const double most = CVS_TG_EDGE_MOST * u;
    if (at - e > most || e - at > most) return e;
    st->s_tg_own++;
    return at;
}

/* TGFLY rev 2 (tinkerglass c48da07, in_vertical): once the field phase is known, the line is in the vertical interval
   (field lines < 10, counted from where the field sync was found, or in the last 5 before the next one). Cameras time
   those pulses loosely: half a microsecond late, they bent the top of the picture by 0.7 samples (tinkerglass). */
static int tg_in_vertical(const cvbs_stream_t *st)
{
    if (!st->v_locked) return 0;
    const int64_t NL = st->NL;
    const int64_t rem = (int64_t)(((uint64_t)st->ln_abs + st->v_off) % (uint64_t)NL);
    const int64_t rin = rem >= (NL + 1) / 2 ? rem - (NL - 1) / 2 : rem;   /* as in do_line: line within field, V at 0 */
    return rin < 10 || (double)rin > 0.5 * (double)NL - 5.0;
}
#endif

/* TGFLY: the line flywheel of tinkerglass-mod-analog (8f1d34b, view/fm_cvbs_demod.c sync_event / h_relock; rev 2:
   v0.9.0), on this decoder's per-line edge event. Not used for the first edge after a hole with GAPW (that keeps
   do_edge's rule). */
static void tg_edge(cvbs_stream_t *st)
{
    const double E = st->E, win = CVS_TG_WIN_US * st->us;
    double best = 0.0;
    int found = edge_near(st, E - st->R, E + st->R, E, 0.0, 0.0, 0.0, &best) && dabs(best - E) <= win;
    if (found) {
        /* in noise a pulse lands in the window now and then: the loop follows only as far as the pulses keep coming
           (tg_q, the share of recent lines that had one); pure noise lands there on some 30 % of lines, unevenly:
           below half, nothing moves */
        st->tg_q += (1.0f - st->tg_q) * (1.0f / 16.0f);
#if CVS_TG_REV >= 2
        /* the slicer said it is a line sync in the window; its timing is taken from the line's own levels */
        const double err = (CVS_TG_OWN ? tg_own_edge(st, best) : best) - E;
        const int vert = CVS_TG_VERT && tg_in_vertical(st);
        if (vert) st->s_tg_vert++;
        const double g = st->tg_q > 0.5f && !vert ? 2.0 * (double)st->tg_q - 1.0 : 0.0, q2 = g * g;
        /* calmer once locked; the first CVS_TG_FAST after a lock as before, as the period is still rough */
        const int fast = st->tg_lines < CVS_TG_FAST;
        const double alpha = fast ? CVS_TG_ALPHA : CVS_TG_ALPHA2, beta = fast ? CVS_TG_BETA : CVS_TG_BETA2;
#else
        const double err = best - E;
        const double g = st->tg_q > 0.5f ? 2.0 * (double)st->tg_q - 1.0 : 0.0, q2 = g * g;
        const double alpha = CVS_TG_ALPHA, beta = CVS_TG_BETA;
#endif
        st->e_fit = E + alpha * q2 * err;
        /* the period is the camera's crystal: learnt fast after a lock, then over some hundred lines */
        if (st->tg_lines < 1024) st->tg_lines++;
#if CVS_TG_REV >= 2
        else if (dabs(st->L - st->Lnom) < 0.001 * st->Lnom)
            st->tg_hold_until = E + (double)CVS_TG_STD_HOLD * st->L;
#endif
        double b = beta * 32.0 / (double)(32 + st->tg_lines);
        if (b < beta / 16.0) b = beta / 16.0;
        st->L = tg_clamp(st, st->L + b * q2 * q2 * err, E);
        st->misses = 0;
        st->n_since = 1;
        st->big_err = 0;
        st->tg_cand = 0;
        st->edge_small = dabs(err) <= 2.0;
    } else {
        /* missing: the line is drawn on the prediction, the phase kept */
        st->e_fit = E;
        st->edge_small = 0;
        st->tg_q -= st->tg_q * (1.0f / 16.0f);
        if (st->n_since < (1 << 20)) st->n_since++;
        st->misses++;
        st->s_edge_miss++;
        /* a sync-wide pulse elsewhere in the line counts for another line phase; when enough in a row agree, that
           phase is taken (a camera or transmitter restarted). Half a line off are the vertical interval's pulses:
           those take three times as many. */
        double c;
        const double at = st->tg_cand > 0 ? E + (double)st->tg_cand_err : E;
        if (edge_near(st, E - 0.5 * st->L, E + 0.5 * st->L, at, 3.5 * st->us, 6.5 * st->us, win, &c)) {
            const double err = c - E;
            if (st->tg_cand > 0 && st->ln_abs - st->tg_cand_ln <= CVS_TG_GAP && dabs(err - (double)st->tg_cand_err) <= win) {
                st->tg_cand++;
                st->tg_cand_err += 0.5f * ((float)err - st->tg_cand_err);
            } else {
                st->tg_cand = 1;
                st->tg_cand_err = (float)err;
            }
            st->tg_cand_ln = st->ln_abs;
            const double off = dabs(err) - 0.5 * st->L;
            const int need = (off < 2.0 * win && off > -2.0 * win) ? 3 * CVS_TG_CAND : CVS_TG_CAND;
            if (st->tg_cand >= need) {
                st->e_fit = c;
                found = 1;
                st->tg_q = 1.0f;
                st->tg_lines = 0;
                st->tg_cand = 0;
                st->misses = 0;
                st->n_since = 1;
                st->s_tg_rephase++;
                /* the camera's timing restarted: its fields too; the next field sync sets the field phase */
                st->v_locked = 0;
                st->v_disagree = 0;
                st->gap_since_v = 1;
            }
        }
    }
    /* locked, but hardly a sync where one is expected for a while: no signal, or a lock taken in noise. Acquiring
       again costs nothing in the first case and is the only way out of the second. */
    st->tg_low = st->tg_q < 0.4f ? st->tg_low + 1 : 0;
    if (st->tg_low >= CVS_TG_LOST) {
        st->s_tg_giveup++;
        st->s_hlost++;
        st->have_unlock = 1;
        st->unlock_e = E;
        h_lose(st, E);
        return;
    }
    st->edge_found = found;
    st->ev_kind = EV_LINE;
    st->ev_at = (uint64_t)(ifl(st->e_fit) + st->tr);
}

static void do_edge(cvbs_stream_t *st)
{
    const int gw = (st->r7 & CVS_R7_GAPW) && st->after_gap == 3;   /* the first edge after a hole */
    if ((st->r7 & CVS_R7_TGFLY) && !gw) { tg_edge(st); return; }
    const double E = st->E, R = gw ? CVS_GAPW_R * st->L : st->R;
    double best;
    int found = edge_near(st, E - R, E + R, E, 0.0, 0.0, 0.0, &best);
    int near = 0;
    if (found && st->misses >= MISS_UNLOCK) {
        /* r7 COAST past 16 misses (only reachable with the bit set): a noise edge anywhere within +-R must neither
           reset the miss count nor move the phase. Only CVS_COAST_CONF edges in a row at the projected line phase
           resume H on the same time base (the line counter ran on, so nothing to re-project); anything else counts
           as a miss, and the 48th unlocks so that enter_track's projection check decides */
        near = dabs(best - E) <= CVS_COAST_TOL;
        if (!near) st->coast_conf = 0;
        if (!near || ++st->coast_conf < CVS_COAST_CONF) found = 0;
    }
    if (found) {
        double err = best - E;
        if (st->misses >= MISS_UNLOCK) {
            st->coast_conf = 0;
            if (st->have_unlock) {
                const double d = (best - st->unlock_e) / st->L;
                if (d > 0.0) st->s_acq_lines += (uint64_t)d;
                st->have_unlock = 0;
            }
        }
        double L = st->L;
        if (gw) {
            /* GAPW: the hole's length was off by err; the source did not re-time, so L stays */
            st->e_fit = best;
            st->big_err = 0;
        } else if (st->n_since >= 8) {
            /* after a gap (>= 8 lines coasted): take the edge, spread the error over the coasted lines, bounded.
               Not after a few missed edges in noise: one false edge there would kick L far off (seen on t_a0c B). */
            st->e_fit = best;
            double dL = 0.5 * err / (double)st->n_since, lim = 0.002 * st->Lnom;
            L += dL < -lim ? -lim : (dL > lim ? lim : dL);
            st->big_err = 0;
        } else if (dabs(err) > 2.0 && ++st->big_err >= ((st->r7 & CVS_R7_FLY) ? CVS_FLY_N : 2)) {
            st->e_fit = best;                 /* two large errors in a row: the source re-timed, jump */
            st->big_err = 0;
        } else if ((st->r7 & CVS_R7_FLY) && dabs(err) > 2.0) {
            st->e_fit = E;                    /* r8 flywheel: an unconfirmed large error is not followed (the line is
                                                 drawn on the PLL prediction, L untouched) */
        } else {
            if (dabs(err) <= 2.0) st->big_err = 0;
            double ga = st->pll_a, gb = st->pll_b;
#if CVS_PLL_ADAPT
            if (st->std_n >= CVS_STD_LINES) { ga = CVS_PLL_A2; gb = CVS_PLL_B2; }
#endif
            st->e_fit = E + ga * err;
            L += gb * err;
        }
        st->n_since = 1;
        double lo = 0.97 * st->Lnom, hi = 1.03 * st->Lnom;
        st->L = L < lo ? lo : (L > hi ? hi : L);
        if (st->r7 & CVS_R7_TGFLY) { st->L = tg_clamp(st, st->L, E); st->tg_cand = 0; }
        st->misses = 0;
        st->edge_small = dabs(err) <= 2.0;
    } else {
        st->e_fit = E;
        st->edge_small = 0;
        if (st->n_since < (1 << 20)) st->n_since++;
        if (st->misses == 0) st->miss_gap = st->after_gap > 0;
        if (!near) st->coast_conf = 0;
        st->misses++;
        st->s_edge_miss++;
        if (st->misses == MISS_UNLOCK) {      /* H lost (with COAST: decoding stops here, see do_line) */
            st->s_hlost++;
            if (st->miss_gap) st->s_hlost_gap++;
            st->have_unlock = 1;
            st->unlock_e = E;
        }
        if (st->misses >= (((st->r7 & CVS_R7_COAST) && st->std_ok) ? 48 : MISS_UNLOCK)) {
            h_lose(st, E);                    /* lost H: re-acquire from here */
            return;
        }
    }
    st->edge_found = found;
    st->ev_kind = EV_LINE;
    st->ev_at = (uint64_t)(ifl(st->e_fit) + st->tr);
}

static int64_t fidx_of(const cvbs_stream_t *st, int64_t ln)
{
    uint64_t f = (uint64_t)ln + st->v_off;
    uint64_t NL = (uint64_t)st->NL;
    return (int64_t)(2u * (f / NL) + ((f % NL) >= (NL + 1u) / 2u));
}

static void v_event(cvbs_stream_t *st, int64_t half_abs, int checked)
{
    int64_t ln_v = half_abs >> 1;
    int h = (int)(half_abs & 1);
    const int64_t NL = st->NL;
    int64_t want = h ? (NL - 1) / 2 : 0;                  /* frame line of this V: 0 (field 0) or 262/312 (field 1) */
    uint32_t off = (uint32_t)((((want - ln_v) % NL) + NL) % NL);
    if (!st->v_locked) {
        st->v_off = off;
        st->v_locked = 1;
        st->v_disagree = 0;
    } else if (off == st->v_off) {
        st->v_disagree = 0;
    } else if (st->r7 & CVS_R7_TGFLY) {
        /* tinkerglass field_sync: a field sync at another phase is noise, or the camera's field phase moved: taken
           after a loss of the line phase, or when CVS_TG_VCAND in a row agree on it (one fewer on a clean signal) */
        (void)checked;
        if (!st->gap_since_v) {
            st->v_disagree = (st->v_disagree > 0 && off == st->v_pend_off) ? st->v_disagree + 1 : 1;
            st->v_pend_off = off;
            if (st->v_disagree < (st->tg_q > 0.8f ? CVS_TG_VCAND - 1 : CVS_TG_VCAND)) { st->s_tg_vreject++; return; }
        }
        st->v_off = off;
        st->v_disagree = 0;
        st->s_vrelocks++;
    } else if ((st->r7 & CVS_R7_VPAT) && !checked) {
        st->v_pend = 1;                                   /* r7: decided at the end of this broad run (v_half) */
        st->v_pend_half = half_abs;
        return;
    } else if (st->r7 & CVS_R7_VPAT) {
        /* r7: a whole broad run at another phase; adopt it after a hole / an unprojected loss, or when it is the
           second such run in a row at the same new phase (an agreeing V in between resets the count) */
        if (st->gap_since_v || (st->v_disagree >= 1 && off == st->v_pend_off)) {
            st->v_off = off;
            st->v_disagree = 0;
            st->s_vrelocks++;
        } else {
            st->v_disagree = 1;
            st->v_pend_off = off;
            return;
        }
    } else {
        st->v_disagree++;
        if (st->v_disagree >= 2 || st->gap_since_v) {
            st->v_off = off;
            st->v_disagree = 0;
            st->s_vrelocks++;
        } else {
            return;
        }
    }
    st->gap_since_v = 0;
    st->s_vseen++;
    st->v_seen_fidx = fidx_of(st, ln_v + h);
}

static void v_half(cvbs_stream_t *st, int64_t half_abs, int broad)
{
    /* a broad run counts only when its start was seen: after a hole or a lock inside the V interval the run would
       start mid-interval, and with gap_since_v set that wrong V phase was adopted at once (round 3, A-2) */
    if (!broad) {
        if (st->v_pend) {
            /* r7 VPAT: a real V interval has 6 (NTSC) / 5 (PAL) broad half-lines between equalising pulses; dark
               picture under a slicer left high by an APL step gives longer runs */
            st->v_pend = 0;
            if (st->vrun >= V_RUN && st->vrun <= (st->is_pal ? 6 : 7)) v_event(st, st->v_pend_half, 1);
            else st->s_vfalse++;
        }
        st->vrun = 0;
        st->v_armed = 1;
        return;
    }
    if (!st->v_armed) return;
    if (st->vrun == 0) st->vrun_start = half_abs;
    st->vrun++;
    if (st->vrun == V_RUN) v_event(st, st->vrun_start, 0);
}

static void render(cvbs_stream_t *st, double e, float lb, float sh)
{
    const int64_t i0 = ifl(e + st->act0 - st->half) - 1;
    const int32_t span = st->span;
    const uint64_t o_hi = (uint64_t)(st->vlen - st->vh - 1), o_lo = (uint64_t)st->vh + 1u;
    int32_t *vl = st->vl;
    for (int32_t j = 0; j < span; j++) {
        uint64_t k = (uint64_t)(i0 + j);
        vl[j] = (int32_t)(PRE(st, k + o_hi) - PRE(st, k - o_lo));   /* vlen * (video boxcar mean) */
    }
    /* y4 = 2c + cm + cp in units of vlen*65536 codes; pixel = (y - lb) * 102 / sh, rounded, clamped (cvbs_snap) */
    const double gain = 102.0 / (double)sh;
    const int64_t G = (int64_t)(gain * 16384.0 / (double)st->vlen + 0.5);
    const int64_t LB4 = (int64_t)((double)lb * 4.0 * (double)st->vlen * 65536.0 + ((double)lb >= 0 ? 0.5 : -0.5));
    const int32_t Sq = st->step_q, Hq = st->half_q;
    int32_t pq = (int32_t)((e + st->act0 - (double)i0) * 65536.0 + 0.5);
    uint8_t *dst = st->line;
    for (int x = 0; x < CVBS_STREAM_W; x++, pq += Sq) {
        int32_t pm = pq - Hq, pp = pq + Hq;
        int32_t i = pq >> 16, im = pm >> 16, ip = pp >> 16;
        int32_t f = pq & 0xffff, fm = pm & 0xffff, fp = pp & 0xffff;
        /* * 65536, not << 16: vl is negative below blanking and a left shift of a negative int is undefined in C
           (same machine code; |vl| <= 127 * vlen, so the product fits) */
        int32_t c  = vl[i] * 65536 + f * (vl[i + 1] - vl[i]);
        int32_t cm = vl[im] * 65536 + fm * (vl[im + 1] - vl[im]);
        int32_t cp = vl[ip] * 65536 + fp * (vl[ip + 1] - vl[ip]);
        int64_t y4 = 2 * (int64_t)c + (int64_t)cm + (int64_t)cp;
        int64_t v = ((y4 - LB4) * G + ((int64_t)1 << 31)) >> 32;
        v = v < 0 ? 0 : (v > 255 ? 255 : v);
        dst[x] = (uint8_t)v;
    }
}

/* r4 F1: the standard from the tracked line length. The 6-line acquisition estimate can pick NTSC for a PAL source
   in noise, and the +-3 % L clamp then lets the wrong standard track it for the whole lock (drone window 1:
   dec_std=NTSC on a 50 Hz camera, the 525-line counter re-phased at every true V, top third in shifted bands).
   After CVS_STD_LINES confident lines the mean of the PLL's L confirms the standard or switches it; a switch drops
   the V phase (the other standard's line counter means nothing) and starts the count again. */
static void std_check(cvbs_stream_t *st)
{
    if (st->std_n == 0) st->std_L = st->L;
    st->std_L += (st->L - st->std_L) * (1.0 / 16.0);
    if (++st->std_n < CVS_STD_LINES) return;
    st->std_n = CVS_STD_LINES;
    const int pal = pal_of_L(st, st->std_L);
    if (pal == st->is_pal) { st->std_ok = 1; return; }
    set_std(st, pal);
    set_line_offsets(st);
    st->v_locked = 0;
    st->v_disagree = 0;
    st->v_seen_fidx = st->last_fidx = st->chk_fidx = -1;
    st->std_n = 0;
    st->std_ok = 0;
    st->s_std_switch++;
}

static void do_line(cvbs_stream_t *st)
{
    if (st->misses >= MISS_UNLOCK && !(st->r7 & CVS_R7_TGFLY)) {
        /* r7 COAST past 16 misses (H lost, coasting at the projected phase for a resume): the line period is
           counted, nothing is decoded and V detection is off (a broad run must be seen from its start after H
           resumes), as in MODE_SLICE without the COAST bit */
        st->vrun = 0;
        st->v_armed = 0;
        st->v_pend = 0;
        st->good_run = 0;
        if (st->after_gap > 0) st->after_gap--;
        st->E = st->e_fit + st->L;
        st->ln_abs++;
        sched_edge(st);
        return;
    }
    uint64_t t0 = cvbs_stream_clock_ns ? cvbs_stream_clock_ns() : 0u;
    const double e = st->e_fit;
    const uint64_t fe = (uint64_t)ifl(e);
    st->s_lines++;
    /* 1. levels and clicks */
    float tip = (float)wsum(st, fe + (uint64_t)st->o_tip0, fe + (uint64_t)st->o_tip1) / (float)(st->o_tip1 - st->o_tip0);
    float por = (float)wsum(st, fe + (uint64_t)st->o_por0, fe + (uint64_t)st->o_por1) / (float)(st->o_por1 - st->o_por0);
    float sh = por - tip;
    int32_t clicks = wclk(st, fe, fe + (uint64_t)st->ce);
    int gate;
    /* TGFLY: the slicer's level is learnt only from lines whose sync was found (tinkerglass SYNC.md), and only while
       syncs come regularly (tg_q >= 0.5): in dead air a noise pulse lands in the window now and then, and levels
       measured around it walked the slicer above blanking, where it then locked onto the front porch */
    const int lv_ok = !(st->r7 & CVS_R7_TGFLY) || (st->edge_found && st->tg_q >= 0.5f);
    if (!lv_ok) {
        gate = 0;
    } else if (st->sg_valid) {
        gate = sh > 0.6f * st->sync_glob && sh < 1.6f * st->sync_glob;
        if (gate && clicks <= LINE_CLICKS_MAX) st->sync_glob += (sh - st->sync_glob) * (1.0f / 32.0f);
    } else {
        gate = sh > 4.0f;
        if (gate && clicks <= LINE_CLICKS_MAX) {
            st->sg_buf[st->sg_n++] = sh;
            if (st->sg_n == 5) { st->sync_glob = median_small(st->sg_buf, 5); st->sg_valid = 1; }
        }
    }
    /* reference for projecting the line counter across a loss of lock: only after 4 confident lines in a row (edge
       found within 2 samples of the prediction, sync height in range, no clicks), so false edges found in noise
       while coasting never move it. The slow mean of L (the PLL's L has ~1e-5 per-line noise) follows the same rule. */
    if (st->edge_small && gate && clicks <= LINE_CLICKS_MAX) {
        std_check(st);
        if (++st->good_run >= 4) {
            st->e_ref = e;
            st->ln_ref = st->ln_abs;
            st->L_ref = st->L;
            st->L_slow += (st->L - st->L_slow) * (1.0 / 1024.0);
            if (st->ls_n < 1000000) st->ls_n++;
        }
    } else {
        st->good_run = 0;
    }
    if (gate) {
        st->lv_por[st->lv_i] = por;
        st->lv_sh[st->lv_i] = sh;
        st->lv_i = st->lv_i + 1 == CVS_LVL_HIST ? 0 : st->lv_i + 1;
        if (st->lv_n < CVS_LVL_HIST) st->lv_n++;
    }
    if ((st->r7 & CVS_R7_RELEVEL) && gate && st->sg_valid && st->lv_n >= 3 && !st->thr_jump) {
        /* r7: this line's own slicer level against the slicer. An AC-coupled VTX moves blank and tip together with
           the APL (window 2: up to ~2 MHz against a 1.45 MHz sync); the 9-line median and the 1/64 follower need
           ~64 lines, and the edge search misses 16 lines before that. Two gated lines in a row more than a quarter
           sync height away, on the same side, re-take the level from this line at once. */
        const float d = (por - 0.5f * sh) - st->thr, q = 0.25f * st->sync_glob, sg = d > 0.0f ? 1.0f : -1.0f;
        if ((d > q || d < -q) && (st->lvl_far == 0 || sg == st->lvl_far_t)) {
            st->lvl_far_t = sg;
            if (++st->lvl_far >= 2) {
                for (int i = 0; i < 3; i++) { st->lv_por[i] = por; st->lv_sh[i] = sh; }
                st->lv_n = st->lv_i = 3;
                st->thr_jump = 1;                 /* taken below from the history (= this line), then 1/n */
                st->lvl_far = 0;
                st->s_relevel++;
            }
        } else {
            st->lvl_far = 0;
        }
    }
    float lb_m = por, sh_m = sh;
    if (st->lv_n >= 3) {
        float a[CVS_LVL_HIST], b[CVS_LVL_HIST];
        for (int i = 0; i < st->lv_n; i++) { a[i] = st->lv_por[i]; b[i] = st->lv_sh[i]; }
        lb_m = median_small(a, st->lv_n);
        sh_m = median_small(b, st->lv_n);
        /* the slicer level must be steady: at a 24-code sync step one code of threshold moves the edge by ~0.6
           samples, so a per-line threshold shows up as horizontal jitter. Jump once, then follow slowly. */
        float t = lb_m - 0.5f * sh_m;
        if (st->thr_jump) { st->thr = t; st->thr_jump = 0; st->thr_n = 1; }
        else { if (st->thr_n < 64) st->thr_n++; st->thr += (t - st->thr) / (float)st->thr_n; }
        st->thrS = iround((double)st->thr * (double)st->W);
#if CVS_CLICK & 2
        /* r5 A2: hold window [tip - m, white + m] from the clamped levels (white = blank + 2.33 / 2.5 sync heights,
           PAL / NTSC), never wider than the fixed rule; a window that is not sane falls back to the fixed rule */
        {
            const float tip_m = lb_m - sh_m, white = lb_m + (st->is_pal ? 2.33f : 2.5f) * sh_m;
            int32_t lo = (int32_t)(tip_m - (float)st->win_m - 0.5f), hi = (int32_t)(white + (float)st->win_m + 0.5f);
            if (lo < -st->click_thr) lo = -st->click_thr;
            if (hi > st->click_thr) hi = st->click_thr;
            if (sh_m <= 0.0f || hi - lo < 2 * st->win_m) { lo = -st->click_thr; hi = st->click_thr; }
            st->win_lo = lo;
            st->win_hi = hi;
        }
#endif
    }
    float lb_r = lb_m;                        /* r8: blank level for render (the 9-line median unless CLAMP) */
    if ((st->r7 & (CVS_R7_CLAMP | CVS_R7_CLAMPT)) && st->lv_n >= 3) {
        const float own = (st->r7 & CVS_R7_CLAMPT) ? tip + sh_m : por, dv = own - lb_m, q = 0.5f * sh_m;
        if (gate && clicks <= LINE_CLICKS_MAX && dv > -q && dv < q) {
            if (!st->clp_ok) { st->clp = own; st->clp_ok = 1; }
            else st->clp += (own - st->clp) * CVS_CLAMP_K;
        } else if (st->clp_ok) {
            st->clp += (lb_m - st->clp) * CVS_CLAMP_K;
        }
        if (st->clp_ok) lb_r = st->clp;
    }
    /* 2. vertical sync: mean of each half-line window against the slicer level */
    {
        float m1 = (float)wsum(st, fe + (uint64_t)st->va0, fe + (uint64_t)st->va1);
        float m2 = (float)wsum(st, fe + (uint64_t)st->vb0, fe + (uint64_t)st->vb1);
        v_half(st, 2 * st->ln_abs, m1 < st->thr * (float)(st->va1 - st->va0));
        v_half(st, 2 * st->ln_abs + 1, m2 < st->thr * (float)(st->vb1 - st->vb0));
    }
    uint64_t t1 = cvbs_stream_clock_ns ? cvbs_stream_clock_ns() : 0u;
    /* 3. placement from the frame line counter */
    if (st->v_locked) {
        const int64_t NL = st->NL;
        int64_t fidx = fidx_of(st, st->ln_abs);
        int64_t rem = (int64_t)(((uint64_t)st->ln_abs + st->v_off) % (uint64_t)NL);
        int field = rem >= (NL + 1) / 2;
        int64_t rin = field ? rem - (NL - 1) / 2 : rem;  /* line within field, V at 0 */
        if (st->last_fidx >= 0 && fidx > st->last_fidx) st->s_fields += (uint64_t)(fidx - st->last_fidx);
        st->last_fidx = fidx;
        if (rin >= 9 && st->chk_fidx != fidx) {
            st->chk_fidx = fidx;
            if (st->v_seen_fidx != fidx) st->s_vmiss++;
        }
        /* r5 A1: a locked field has >= CVS_LOCKED_FIELD_H lines with their own measured H edge */
        if (fidx != st->lf_fidx) { st->lf_fidx = fidx; st->lf_fresh = 0; st->lf_rows = 0; }
        if (st->edge_found && ++st->lf_fresh == CVS_LOCKED_FIELD_H) {
            st->s_locked_fields++;
            st->s_locked_rows += (uint64_t)st->lf_rows;
        }
        int row = (int)(field ? rem - (NL + 1) / 2 - st->first_active : rem - st->first_active);
        if (row >= 0 && row < st->out_h) {
            st->lf_rows++;
            if (st->lf_fresh >= CVS_LOCKED_FIELD_H) st->s_locked_rows++;
            uint32_t flags = 0;
            if (st->v_seen_fidx != fidx) flags |= CVBS_LF_FLYWHEEL;
            if (st->after_gap > 0) flags |= CVBS_LF_AFTER_GAP;
            if (clicks > LINE_CLICKS_MAX || !gate || !st->edge_found) flags |= CVBS_LF_NOISY;
            render(st, e, lb_r, sh_m);
            int64_t lag = (int64_t)st->pos - (int64_t)ifl(e + st->L);
            st->last_lag = lag;
            if (lag < st->lag_min) st->lag_min = lag;
            if (lag > st->lag_max) st->lag_max = lag;
            st->lag_sum += lag;
            st->lag_n++;
            st->s_lines_out++;
            if (flags & CVBS_LF_NOISY) st->s_noisy++;
            if (st->cb) st->cb(st->ctx, row, field, st->line, st->base + (uint64_t)ifl(e + 0.5), flags);
        }
    } else {
        st->s_unplaced++;
    }
    if (!st->edge_found) st->s_flywheel_lines++;
    if (st->after_gap > 0) st->after_gap--;
    /* 4. next line */
    st->E = st->e_fit + st->L;
    st->ln_abs++;
    sched_edge(st);
    if (cvbs_stream_clock_ns) {
        uint64_t t2 = cvbs_stream_clock_ns();
        st->prof_ns[2] += t1 - t0;
        st->prof_ns[3] += t2 - t1;
    }
}

/* ---------------- acquisition ---------------- */
static int acq_on_h(cvbs_stream_t *st, double fall)
{
    if (st->acq_have_prev) {
        double sp = fall - st->acq_prevH;
        int ok = dabs(sp - st->Ln_ntsc) < 0.03 * st->Ln_ntsc || dabs(sp - st->Ln_pal) < 0.03 * st->Ln_pal;
        if (ok) {
            if (st->acq_run == 0) st->acq_first = st->acq_prevH;
            st->acq_run++;
        } else {
            st->acq_run = 0;
        }
    }
    st->acq_prevH = fall;
    st->acq_have_prev = 1;
    if (st->acq_run >= ACQ_RUN) {
        enter_track(st, fall, (fall - st->acq_first) / (double)st->acq_run);
        return 1;
    }
    return 0;
}

static void acq_scan(cvbs_stream_t *st)
{
    /* CVS_CLICK & 1: the newest sample may still be corrected by the despiker, so the scan stops one sample early */
    int64_t kmax = (int64_t)st->pos - (int64_t)(st->W - st->hb) - ((CVS_CLICK & 1) ? 1 : 0);
    /* a slicer level that moved by more than ~0.075 rad (3 codes at 127 per pi) is re-adopted while unlocked */
    const float thr_step = (float)st->click_thr * (1.0f / 35.0f);
    for (int64_t k = (int64_t)st->acq_k; k <= kmax; k++) {
        int32_t s = Sbox(st, (uint64_t)k);
        /* level histogram, every 4th sample, in windows of ACQ_HIST_N samples. It keeps running while the slicer
           searches: a threshold from noise (receiver on before the drone) or from the previous source would sit
           outside the sync range of a signal with another carrier offset, and the decoder would never lock. */
        if ((k & 3) == 0) {
            int32_t b = (s + 128 * st->W) / st->W;
            b = b < 0 ? 0 : (b > 255 ? 255 : b);
            st->hist[b]++;
            st->hist_cnt++;
        }
        if ((uint64_t)k + 1u >= st->hist_end) {
            float t = hist_thr(st);
            hist_reset(st, (uint64_t)k + 1u);
            if (st->mode == MODE_HIST) {
                st->thr = t;
                st->thrS = iround((double)st->thr * (double)st->W);
                st->mode = MODE_SLICE;
                st->sl_below = 0;
                st->sl_prev = s;
                st->acq_k0 = (uint64_t)k + 1u;
                continue;
            }
            if (dabs((double)(t - st->thr)) >= (double)thr_step) {
                /* new level: forget the H run; treat the current sample as inside a pulse whose start was not
                   seen (its rising edge fails the width test), so no edge mixes the two thresholds */
                st->thr = t;
                st->thrS = iround((double)st->thr * (double)st->W);
                st->acq_run = 0;
                st->acq_have_prev = 0;
                st->sl_below = 1;
                st->sl_fall_k = (uint64_t)k + (1u << 30);
                st->s_thr_redo++;
            }
        } else if (st->mode == MODE_HIST) {
            continue;
        }
        int below = s < st->thrS;
        if (below && !st->sl_below) {
            st->sl_fall = ((uint64_t)k > st->acq_k0 && st->sl_prev != s)
                              ? (double)(k - 1) + (double)(st->sl_prev - st->thrS) / (double)(st->sl_prev - s)
                              : (double)k;
            st->sl_fall_k = (uint64_t)k;
        } else if (!below && st->sl_below && (uint64_t)k > st->acq_k0) {
            int32_t w = (int32_t)((uint64_t)k - st->sl_fall_k);
            if (w >= st->wH0 && w <= st->wH1 && acq_on_h(st, st->sl_fall)) {
                st->acq_k = (uint64_t)k + 1u;
                return;
            }
        }
        st->sl_below = below;
        st->sl_prev = s;
    }
    if (kmax + 1 > (int64_t)st->acq_k) st->acq_k = (uint64_t)(kmax + 1);
}

static void run_events(cvbs_stream_t *st)
{
    for (;;) {
        if (st->mode == MODE_TRACK) {
            if (st->pos < st->ev_at) return;
            if (st->ev_kind == EV_EDGE) {
                uint64_t t0 = cvbs_stream_clock_ns ? cvbs_stream_clock_ns() : 0u;
                do_edge(st);
                if (cvbs_stream_clock_ns) st->prof_ns[1] += cvbs_stream_clock_ns() - t0;
            } else {
                do_line(st);
            }
        } else {
            uint64_t t0 = cvbs_stream_clock_ns ? cvbs_stream_clock_ns() : 0u;
            acq_scan(st);
            if (cvbs_stream_clock_ns) st->prof_ns[4] += cvbs_stream_clock_ns() - t0;
            if (st->mode != MODE_TRACK) return;
        }
    }
}

/* first sample, or a full restart: internal index 0 = sample_index sidx */
static void start_at(cvbs_stream_t *st, uint64_t sidx)
{
    st->started = 1;
    st->base = sidx;
    st->pos = st->valid_from = 0u;
    st->pre[CVS_MASK] = st->P;                       /* prefix sum "before" internal index 0 */
    st->cpre[CVS_MASK] = st->C;
    acq_restart(st, 0);
}

/* backwards jump or a forward jump > CVS_RESTART_FRAMES: start over at O(1) cost, keeping the configuration and
   the counters (H, V and the levels are measured again; the old line counter means nothing for this time base) */
static void restart(cvbs_stream_t *st, uint64_t sidx)
{
    cvbs_line_fn cb = st->cb;
    void *ctx = st->ctx;
    uint32_t fs = st->fs_hz;
    int32_t ct = st->click_thr, jt = st->jump_thr, cpp = st->cpp;
    double a = st->pll_a, b = st->pll_b;
    uint64_t k[15] = { st->s_lines_out, st->s_fields, st->s_vseen, st->s_vmiss, st->s_gaps + 1u, st->s_noisy,
                       st->s_unplaced, st->s_hlocks, st->s_vrelocks, st->s_edge_miss, st->s_lines, st->s_thr_redo,
                       st->s_vdrop, st->s_restarts + 1u, st->s_std_switch };
    uint64_t k5[4] = { st->s_locked_fields, st->s_flywheel_lines, st->s_locked_rows, st->s_despiked };
    uint64_t k7[5] = { st->s_relevel, st->s_vfalse, st->s_hlost, st->s_hlost_gap, st->s_acq_lines };
    base_init(st, fs, cb, ctx, ct, jt, a, b);
    set_click_cfg(st, cpp);
    st->s_locked_fields = k5[0]; st->s_flywheel_lines = k5[1]; st->s_locked_rows = k5[2]; st->s_despiked = k5[3];
    st->s_relevel = k7[0]; st->s_vfalse = k7[1]; st->s_hlost = k7[2]; st->s_hlost_gap = k7[3]; st->s_acq_lines = k7[4];
    st->s_lines_out = k[0]; st->s_fields = k[1]; st->s_vseen = k[2]; st->s_vmiss = k[3]; st->s_gaps = k[4];
    st->s_noisy = k[5]; st->s_unplaced = k[6]; st->s_hlocks = k[7]; st->s_vrelocks = k[8]; st->s_edge_miss = k[9];
    st->s_lines = k[10]; st->s_thr_redo = k[11]; st->s_vdrop = k[12]; st->s_restarts = k[13];
    st->s_std_switch = k[14];
    start_at(st, sidx);
}

static void handle_gap(cvbs_stream_t *st, uint64_t sidx_abs)
{
    /* internal index of the new data; wraps to a huge value when sidx_abs < base (treated as a huge jump) */
    const uint64_t sidx = sidx_abs - st->base;
    const double lim = (double)CVS_RESTART_FRAMES * (double)st->NL * st->L;
    if (sidx < st->pos || (double)(sidx - st->pos) > lim) {
        /* time went backwards, or a jump so long (or a garbage index) that the line counter cannot be carried
           across it: skipping it line by line would cost time in proportion to the jump */
        restart(st, sidx_abs);
        return;
    }
    st->s_gaps++;
    st->ds_n = 0;                            /* the despiker never mixes samples across a hole */
    st->pos = st->valid_from = sidx;
    st->pre[(sidx - 1u) & CVS_MASK] = st->P;
    st->cpre[(sidx - 1u) & CVS_MASK] = st->C;
    if (!CVS_HOLE_V2) st->gap_since_v = 1;
    st->after_gap = 3;
    st->vrun = 0;
    st->v_armed = 0;
    st->v_pend = 0;
    if (st->mode == MODE_TRACK) {
        if (st->ev_kind == EV_LINE) {        /* that line is incomplete: drop it */
            st->E = st->e_fit + st->L;
            st->ln_abs++;
        }
        /* at most CVS_RESTART_FRAMES * NL (+1) passes: the jump is bounded above */
        /* GAPW: the whole wide window of the first edge must lie in the new data */
        const double Rg = (st->r7 & CVS_R7_GAPW) ? CVS_GAPW_R * st->L : st->R;
        const double need = (double)(sidx + (uint64_t)st->hb) + 2.0 + (CVS_EDGE_AFTER_GAP ? -st->R : Rg);
        while (st->E - Rg < need) {
            st->E += st->L;
            st->ln_abs++;
            if (st->n_since < (1 << 20)) st->n_since++;
        }
        sched_edge(st);
    } else {
        /* a hole does not change the source levels: the level window keeps its counts and its remaining length.
           Restarting it here (round 2) never let a 16384-sample window finish when every 15360-sample record
           follows a hole (live M7: 76 % of records, 100 % on the G2 ring), so the picture stayed black. */
        const uint64_t rem = st->hist_end > st->acq_k ? st->hist_end - st->acq_k : 1u;
        acq_rewind(st);
        st->hist_end = st->acq_k + rem;
    }
}

void cvbs_stream_feed(cvbs_stream_t *st, const int8_t *ph, uint32_t n, uint64_t sample_index)
{
    if (n == 0u) return;
    if (!st->started) start_at(st, sample_index);
    else if (sample_index - st->base != st->pos) handle_gap(st, sample_index);
    uint32_t i = 0;
    while (i < n) {
        uint64_t lim = st->pos + (uint64_t)(n - i);
        if (lim > st->pos + 4096u) lim = st->pos + 4096u;
        if (st->mode == MODE_TRACK) {
            if (st->ev_at > st->pos && st->ev_at < lim) lim = st->ev_at;
        } else if (lim > st->pos + 1024u) {
            lim = st->pos + 1024u;
        }
        uint32_t m = (uint32_t)(lim - st->pos);
        if (st->mode == MODE_TRACK && st->ev_at <= st->pos) m = 0;
        if (m) {
            uint64_t t0 = cvbs_stream_clock_ns ? cvbs_stream_clock_ns() : 0u;
            hot(st, ph + i, m);
            if (cvbs_stream_clock_ns) st->prof_ns[0] += cvbs_stream_clock_ns() - t0;
            i += m;
        }
        run_events(st);
    }
}

void cvbs_stream_get_stats(const cvbs_stream_t *st, cvbs_stream_stats_t *out)
{
    out->samples = st->started ? st->base + st->pos : 0u;   /* absolute index of the next sample, not a count */
    out->lines_out = st->s_lines_out;
    out->fields = st->s_fields;
    out->vsync_seen = st->s_vseen;
    out->vsync_missed_flywheel = st->s_vmiss;
    out->gaps = st->s_gaps;
    out->lines_noisy = st->s_noisy;
    out->locked = (st->mode == MODE_TRACK && st->v_locked) ? 1u : 0u;
    out->is_pal = (uint32_t)st->is_pal;
    out->line_samples = (float)st->L;
    out->line_samples_mean = (float)st->L_slow;
    out->hlocks = st->s_hlocks;
    out->vdrop = st->s_vdrop;
    out->vrelocks = st->s_vrelocks;
    out->std_switches = st->s_std_switch;
    out->unplaced = st->s_unplaced;
    out->locked_fields = st->s_locked_fields;
    out->flywheel_lines = st->s_flywheel_lines;
    out->locked_rows = st->s_locked_rows;
    out->relevels = st->s_relevel;
    out->vfalse = st->s_vfalse;
    out->hlost = st->s_hlost;
    out->hlost_gap = st->s_hlost_gap;
    out->acq_lines = st->s_acq_lines;
}
