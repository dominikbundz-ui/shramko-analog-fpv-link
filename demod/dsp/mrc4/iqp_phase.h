// SPDX-License-Identifier: MIT
// Copyright (c) 2026 LAP87 and contributors (https://github.com/LAP87/OpenDJI, sdr/)
/*
 * iqp_phase.h — the phase-byte table and shift picker that mrc4.c and its test use.
 *
 * Provenance: a subset of view/iq_pack.h from tinkerglass-org/tinkerglass-mod-analog at commit
 * 8f1d34b22454f5da540c87a46fb7d7d121500d7b (SHA-256 of that file
 * 8e5f0af6e93d4b384d2ff1416e072147a02fa6d970efa78a6ab351efedff5eeb), which in turn carries OpenDJI's
 * MIT `sdr/iq_pack.h`. The functions below are copied unchanged; the hook commands, frame and stats
 * structs, the packers and the ARM assembly loops of that file are left out because nothing here uses
 * them. MIT licence text: LICENSE.OpenDJI in this directory (tinkerglass's view/LICENSE.OpenDJI, verbatim).
 *
 * IQP_FMT_PHASE8: the angle atan2(Q, I) in 1/256 turn, looked up from the top 7 + 6 bits of I and Q
 * ("top" = bits [shift+6 : shift] of the 16-bit sample, shift picked per frame from the level).
 * Truncation, no rounding: the table holds the angle of the centre of each truncation cell, so
 * truncating adds no offset. Integer only.
 */
#ifndef IQP_PHASE_H
#define IQP_PHASE_H

#include <stdint.h>

#define IQP_FMT_PHASE8        1u
#define IQP_FMT_IQ44          2u
#define IQP_LUT_SIZE          8192u   /* 7 + 7 bit phase table, the half with Q >= 0 */
#define IQP_SHIFT_MAX_PHASE8  9u      /* bits [15:9]: the largest shift that stays inside 16 bits */
#define IQP_SHIFT_MAX_IQ44    12u     /* bits [15:12] */

/* Angle of the vector (x, y) in 1/65536 turn. |x|, |y| < 65536. Error below 2 units. */
static inline uint32_t iqp_angle16(int32_t y, int32_t x)
{
    const uint32_t ax = (uint32_t)(x < 0 ? -x : x), ay = (uint32_t)(y < 0 ? -y : y);
    const uint32_t mx = ax > ay ? ax : ay, mn = ax > ay ? ay : ax;
    uint32_t a = 0u;                                /* first octant, 0 .. 8192 */
    if (mx != 0u) {
        const int32_t q  = (int32_t)((mn << 15) / mx);          /* Q15 */
        const int32_t q2 = (q * q) >> 15;
        /* atan(q) = q (a1 + a3 q^2 + a5 q^4 + a7 q^6 + a9 q^8), |error| <= 1e-5 rad
         * (Abramowitz & Stegun 4.4.49), coefficients in Q15 */
        int32_t p = 683;
        p = -2790  + ((p * q2) >> 15);
        p = 5903   + ((p * q2) >> 15);
        p = -10823 + ((p * q2) >> 15);
        p = 32764  + ((p * q2) >> 15);
        const uint32_t rad_q15 = (uint32_t)((p * q) >> 15);     /* 0 .. 25736 */
        a = (rad_q15 * 10430u + 16384u) >> 15;                  /* * 65536 / (2 pi) / 32768 */
    }
    if (ay > ax) a = 16384u - a;
    if (x < 0)   a = 32768u - a;
    if (y < 0)   a = 65536u - a;
    return a & 0xffffu;
}

/* Phase byte of the truncation cell (i, q), i and q being signed cell indices */
static inline uint8_t iqp_cell_phase(int32_t i, int32_t q)
{
    return (uint8_t)((iqp_angle16(2 * q + 1, 2 * i + 1) + 128u) >> 8);
}

/* lut[(I7 << 6) | Q6]: I7 a 7-bit two's complement cell index, Q6 the cell index of a Q >= 0. A
 * sample with Q < 0 is looked up as its opposite, half a turn away: complementing every bit of
 * both indices gives exactly the opposite cell. */
static inline void iqp_build_phase_lut(uint8_t lut[IQP_LUT_SIZE])
{
    for (uint32_t idx = 0; idx < IQP_LUT_SIZE; idx++) {
        const int32_t i = (int32_t)((idx >> 6) ^ 64u) - 64;
        const int32_t q = (int32_t)(idx & 63u);
        lut[idx] = iqp_cell_phase(i, q);
    }
}

/* Phase byte of a ring word (I in the low half, Q in the high half) */
static inline __attribute__((always_inline)) uint32_t
iqp_phase_byte(uint32_t w, const uint32_t shift, const uint8_t *lut)
{
    const uint32_t s = (uint32_t)((int32_t)w >> 31);    /* all ones for Q < 0 */
    const uint32_t v = (w ^ s) >> shift;
    return lut[((v & 127u) << 6) | ((v >> 16) & 63u)] ^ (s & 128u);
}

/* Shift for the next frame from the level of the last one. PHASE8 wants the peak within
 * 40 of its 63 steps (the rest is headroom for fades and noise bursts), IQ44 within 3 bits. The current
 * shift is kept while the level stays in a 3:1 window around the target. */
static inline uint32_t iqp_pick_shift(uint32_t fmt, uint32_t peak, uint32_t cur)
{
    const uint32_t hi  = (fmt == IQP_FMT_IQ44) ? 6u : 40u;
    const uint32_t max = (fmt == IQP_FMT_IQ44) ? IQP_SHIFT_MAX_IQ44 : IQP_SHIFT_MAX_PHASE8;
    if (cur <= max) {
        const uint32_t v = peak >> cur;
        if (v <= hi + hi / 4u && v >= hi / 3u) return cur;
    }
    uint32_t s = 0u;
    while ((peak >> s) > hi && s < max) s++;
    return s;
}

/* max(|I|, |Q|) of a ring word into pk */
#define IQP_PEAK_UPDATE(pk, w)                                          \
    do {                                                                \
        int32_t i_ = (int16_t)((w) & 0xffffu), q_ = (int16_t)((w) >> 16); \
        if (i_ < 0) i_ = -i_;                                           \
        if (q_ < 0) q_ = -q_;                                           \
        if ((uint32_t)i_ > (pk)) (pk) = (uint32_t)i_;                   \
        if ((uint32_t)q_ > (pk)) (pk) = (uint32_t)q_;                   \
    } while (0)

#endif /* IQP_PHASE_H */
