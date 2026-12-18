/* SPDX-License-Identifier: AGPL-3.0-or-later
 * test_mrc4_phase_noise.c — our own check on top of the upstream test_mrc4.c (issue #34).
 *
 * Why: our two-lane pair captures (t_a0c, b5_0c) always have one lane whose phase is not locked to the
 * other's, and pre-detection (complex-sum) combining lost to selection on them (docs/latency/
 * ECOSYSTEM-DEEPDIVE-1211.md, M3: 7-9 clicks/1000 against 0). mrc4 is pre-detection combining, so before
 * it goes anywhere near the live path it must show that a branch whose phase wanders is weighed down to
 * nothing rather than fading the sum. mrc4 weighs branch k by its correlation with the reference over a
 * frame (4094 samples here), and a branch with a random-walk phase averages that correlation towards 0.
 *
 * Same synthetic FM signal and SNR measure as test_mrc4.c (3 MHz deviation at 15.36 MS/s, a 15.734 kHz
 * line-rate envelope on a 0.9 MHz tone, per-antenna rotation, DC and noise, 16-bit samples >> 4 into
 * int8 as the dump engine writes them). Each "wandering" branch gets its own Wiener phase noise of
 * sigma per sample. Pass criteria (gain = four - one, in dB of the 3-sample-averaged phase-step SNR):
 *   - 1 clean + 3 fast-wandering (sigma 0.3 rad/sample, decorrelated in ~11 samples): gain >= -0.5 dB;
 *   - 1 clean + 3 wandering (sigma 0.05 rad/sample, decorrelated in ~400 samples): gain >= -0.5 dB;
 *   - 1 clean + 3 slowly wandering (sigma 0.005, ~40000 samples): gain >= -0.5 dB;
 *   - 2 clean + 2 wandering (sigma 0.05): gain >= +2.0 dB (the coherent pair keeps its ~3 dB).
 * Build (from the repository root):
 *   cc -O2 -std=gnu11 -I demod/dsp/mrc4 -o test_mrc4_phase_noise \
 *       demod/dsp/mrc4/test_mrc4_phase_noise.c demod/dsp/mrc4/mrc4.c -lm
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "iqp_phase.h"
#include "mrc4.h"

#define FS 15.36e6
#define N  122800
#define FR 4094

static double gauss(void)
{
    double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = (rand() + 1.0) / (RAND_MAX + 2.0);
    return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}
static int16_t sat16(double v) { long a = lrint(v); return (int16_t)(a > 32767 ? 32767 : a < -32768 ? -32768 : a); }
static int8_t q8(int16_t v) { int a = v >> 4; return (int8_t)(a > 127 ? 127 : a < -128 ? -128 : a); }

static double snr(const int *got, const double *want, int n)
{
    double sg = 0, se = 0;
    for (int k = 3; k < n; k++) {
        double g = (got[k] + got[k - 1] + got[k - 2]) / 3.0, w = (want[k] + want[k - 1] + want[k - 2]) / 3.0;
        sg += w * w; se += (g - w) * (g - w);
    }
    return 10 * log10(sg / se);
}

/* antenna 0 is always clean; wander[a] is antenna a's phase-noise sigma per sample (0: locked) */
static void run(double cnr, const double wander[4], double *one, double *four)
{
    static int16_t X[N][8]; static double want[N], ph_at[N]; static int g1[N], g4[N];
    static int8_t buf[8 * FR]; static uint8_t lut[IQP_LUT_SIZE], out[FR]; static int built;
    if (!built) { iqp_build_phase_lut(lut); built = 1; }
    const double amp = 1500, sigma = amp / sqrt(2 * pow(10, cnr / 10));
    const double rot[4] = { 0, 1.3, -2.1, 0.7 }, dc[4][2] = { { 40, -25 }, { -30, 15 }, { 20, 35 }, { -10, -40 } };
    double ph = 0, walk[4] = { 0, 0, 0, 0 };
    for (int n = 0; n < N; n++) {
        const double t = n / FS, video = 0.5 + 0.4 * sin(2 * M_PI * 15734 * t) * sin(2 * M_PI * 0.9e6 * t);
        ph += 2 * M_PI * 3.0e6 * (video - 0.5) / FS; ph_at[n] = ph;
        for (int a = 0; a < 4; a++) {
            walk[a] += wander[a] * gauss();
            X[n][2 * a] = sat16(amp * cos(ph + rot[a] + walk[a]) + sigma * gauss() + dc[a][0]);
            X[n][2 * a + 1] = sat16(amp * sin(ph + rot[a] + walk[a]) + sigma * gauss() + dc[a][1]);
        }
    }
    for (int n = 1; n < N; n++) want[n] = (ph_at[n] - ph_at[n - 1]) * 256 / (2 * M_PI);
    /* one antenna (0, the clean one), 16-bit samples, the PHASE8 path as the stream sends it today */
    int prev = 0;
    uint32_t sh = 99;
    for (int f0 = 0; f0 + FR <= N; f0 += FR) {
        uint32_t pk = 0;
        for (int k = 0; k < FR; k += 16)
            IQP_PEAK_UPDATE(pk, ((uint32_t)(uint16_t)X[f0 + k][0]) | ((uint32_t)(uint16_t)X[f0 + k][1] << 16));
        sh = iqp_pick_shift(IQP_FMT_PHASE8, pk, sh);
        for (int k = 0; k < FR; k++) {
            const uint8_t o = (uint8_t)iqp_phase_byte(((uint32_t)(uint16_t)X[f0 + k][0]) | ((uint32_t)(uint16_t)X[f0 + k][1] << 16), sh, lut);
            g1[f0 + k] = (int8_t)(uint8_t)(o - prev); prev = o;
        }
    }
    /* four antennas, 8-bit, combined */
    prev = 0;
    mrc4_t m; mrc4_reset(&m);
    for (int f0 = 0; f0 + FR <= N; f0 += FR) {
        for (int k = 0; k < FR; k++) for (int j = 0; j < 8; j++) buf[8 * k + j] = q8(X[f0 + k][j]);
        mrc4_phase(&m, buf, FR, lut, out);
        for (int k = 0; k < FR; k++) { g4[f0 + k] = (int8_t)(uint8_t)(out[k] - prev); prev = out[k]; }
    }
    const int n = N / FR * FR;
    *one = snr(g1 + FR, want + FR, n - FR); *four = snr(g4 + FR, want + FR, n - FR);
}

int main(void)
{
    int fails = 0; double a, b;
    static const struct { const char *name; double w[4]; double cnr, min; } T[] = {
        { "1 + 3 wander .3", { 0, 0.3, 0.3, 0.3 }, 14, -0.5 },
        { "1 + 3 wander .05", { 0, 0.05, 0.05, 0.05 }, 14, -0.5 },
        { "1 + 3 wander .005", { 0, 0.005, 0.005, 0.005 }, 14, -0.5 },
        { "2 + 2 wander .05", { 0, 0.05, 0, 0.05 }, 14, 2.0 },
    };
    srand(1);
    printf("antennas            CNR   one: SNR dB  four: SNR dB   gain   min\n");
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        run(T[i].cnr, T[i].w, &a, &b);
        printf("%-18s %4.0f      %6.1f       %6.1f     %+5.1f  %+5.1f\n", T[i].name, T[i].cnr, a, b, b - a, T[i].min);
        if (b - a < T[i].min) fails++;
    }
    printf(fails ? "FAILED %d\n" : "mrc4 phase noise: ok\n", fails);
    return fails ? 1 : 0;
}
