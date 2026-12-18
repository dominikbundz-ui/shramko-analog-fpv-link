// SPDX-License-Identifier: AGPL-3.0-or-later
/* Ported from tinkerglass-org/tinkerglass-mod-analog @ 8f1d34b22454f5da540c87a46fb7d7d121500d7b, view/mrc4.h
 * (upstream SHA-256 edcd1322a808ca51bf108684c5251c40a1a9d60edc8861f659fd3f628281750c), AGPL-3.0-or-later, Copyright (c) 2026 Zuim; see NOTICE.tinkerglass (section 7(b)
 * attribution terms of toolya apply) and THIRD_PARTY.md. Changes here: none (the API is the same). */
/* Four antennas into one phase stream (IQP_FMT_IQ8X4 frames: each sample [I0 Q0 I1 Q1 I2 Q2 I3 Q3] as int8, as the
 * radio's dump engine writes them for three or four antennas). Maximal ratio combining: antenna k is weighed by
 * conj(c_k) / sqrt(p_r), c_k the correlation of k with the strongest antenna r, p_r its power; that turns each onto r
 * and weighs it by its amplitude (the receivers' noise is about equal). */
#ifndef ANALOG_MRC4_H
#define ANALOG_MRC4_H
#include <stdint.h>

typedef struct {
    float cr[4], ci[4], p[4];   /* sums, smoothed over frames */
    int have, ref;
    int dc;                     /* the samples' bias, -dc/4 in I and Q (the dump's >> 4, and at 20 MHz the averaging, round down) */
} mrc4_t;

void mrc4_reset(mrc4_t *m);
/* s: n samples of 8 bytes; phase bytes (as IQP_FMT_PHASE8) into ph */
void mrc4_phase(mrc4_t *m, const int8_t *s, int n, const uint8_t *lut, uint8_t *ph);
/* the same combined samples as I and Q (for iqlp.h), before their phase is taken */
void mrc4_iq(mrc4_t *m, const int8_t *s, int n, int16_t *yi, int16_t *yq);
#endif
