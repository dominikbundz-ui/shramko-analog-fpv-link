/* SPDX-License-Identifier: AGPL-3.0-or-later
 * burst_ab: A/B of the colour killer and burst reference of the live decoder (colour-live/source/daemon_c1/stream/
 * cvbs_stream.c), CVS_BURST_PAIR 0 (AnalG3N's PLL killer, the default) against 1 / 2 (tinkerglass-mod-analog's burst
 * agreement of consecutive lines) and 3 (as 1, plus tinkerglass v0.9.0's NTSC switch from the burst smoothed over lines). PC only; nothing here talks to a device.
 *
 * Two inputs:
 *   synthetic  525-line interlaced NTSC, SMPTE 75 % bars, burst on -U at --burst x the standard 40 IRE p-p (1 = 20 IRE
 *              peak), VTX subcarrier off by --ppm, white Gaussian noise of --noise codes on the int8 FM phase codes
 *              (code = -30 + IRE). --burst 0 --chroma 0 is the false-colour test: no burst, no colour, only noise.
 *   --iq FILE  a 15.36 MS/s single-antenna recording (demod/data/s8_*.iq) through the FM discriminator of the live hook
 *              (fmk_one_block of docs/latency/prior-art/kernel/fm_mrc_lut.h, as colour-live/tools/iq1_to_ph.c), fed
 *              --loop times end to end (a seam every 10.9 ms, as colour_replay.sh's looped replay).
 *
 * Prints one line: rows, colour share of the active rows (20 .. 220 synthetic, all rows on a file), and on synthetic
 * input the hue error of the bars (mean over rows, and RMS over single rows: the per-row jitter you see as hue noise)
 * and the mean |Cb,Cr| of the bars in codes (saturation; compare between runs); on a file the row-to-row jitter of the burst reference
 * (deg RMS) and of the row's mean hue. --ppm-out FILE writes the last delivered field as a PPM (Y + Cb,Cr, BT.601).
 *
 * Build (scalar, x86-64):  D=colour-live/source/daemon_c1/stream
 *   gcc -O2 -std=gnu11 -D_GNU_SOURCE -I$D -Idocs/latency/prior-art/kernel -DCVS_BURST_PAIR=M \
 *       -o burst_ab_M colour-live/tools/colour_bench/burst_ab.c $D/cvbs_stream.c -lm
 */
#include "cvbs_stream.h"
#include "cvbs_stream_impl.h"
#include "fm_mrc_lut.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint32_t cvbs_stream_colour;

#define FS 15360000u
static const double FSC = 3579545.45;
typedef struct { double y, cpp, ph; } bar_t;
static const bar_t BARS[7] = {
    {76.9, 0.0, 0.0}, {69.0, 62.1, 167.1}, {56.1, 87.7, 283.5}, {48.2, 81.9, 240.7},
    {36.2, 81.9, 60.7}, {28.2, 87.7, 103.5}, {15.4, 62.1, 347.1},
};
static const double R_[7] = {.75,.75,0,0,.75,.75,0}, G_[7] = {.75,.75,.75,.75,0,0,0}, B_[7] = {.75,0,.75,0,.75,0,.75};

typedef struct {
    const cvbs_stream_t *st;
    int synth, measure;
    long rows, act_rows, colour_rows;
    /* synthetic: per bar sums of the row means, of the squared row errors */
    double sum_cb[7], sum_cr[7], e2[7], sat[7]; long n[7];
    /* file: row-to-row jitter */
    int have_prev; double prev_ref, prev_hue; double dj2, dh2; long nj, nh;
    uint8_t img_y[CVBS_STREAM_H_MAX][CVBS_STREAM_W], img_uv[CVBS_STREAM_H_MAX][CVBS_STREAM_W];
    int img_field, img_rows;
} ctx_t;

static double want_hue(int b)
{
    double Y = 0.299 * R_[b] + 0.587 * G_[b] + 0.114 * B_[b];
    return atan2(0.713 * (R_[b] - Y), 0.564 * (B_[b] - Y)) * 180.0 / M_PI;
}
static void on_line(void *vctx, int row, int field, const uint8_t *luma, uint64_t sync_index, uint32_t flags)
{
    ctx_t *c = vctx;
    (void)sync_index; (void)flags;
    c->rows++;
    if (row >= 0 && row < CVBS_STREAM_H_MAX) {
        if (field != c->img_field) { c->img_field = field; c->img_rows = 0; }
        memcpy(c->img_y[row], luma, CVBS_STREAM_W);
        memcpy(c->img_uv[row], c->st->uv, CVBS_STREAM_W);
        if (row + 1 > c->img_rows) c->img_rows = row + 1;
    }
    if (!c->measure) return;
    if (c->synth && (row < 20 || row > 220)) return;
    c->act_rows++;
    if (!c->st->uv_on) { c->have_prev = 0; return; }
    c->colour_rows++;
    if (c->synth) {
        for (int b = 1; b < 7; b++) {
            int xa = (int)((b + 0.25) * CVBS_STREAM_W / 7.0) & ~1, xb = (int)((b + 0.75) * CVBS_STREAM_W / 7.0) & ~1;
            double cb = 0, cr = 0; int k = 0;
            for (int x = xa; x < xb; x += 2, k++) { cb += c->st->uv[x] - 128.0; cr += c->st->uv[x + 1] - 128.0; }
            cb /= k; cr /= k;
            double e = remainder(atan2(cr, cb) * 180.0 / M_PI - want_hue(b), 360.0);
            c->sum_cb[b] += cb; c->sum_cr[b] += cr; c->e2[b] += e * e; c->sat[b] += hypot(cb, cr); c->n[b]++;
        }
    } else {
        double ref = atan2(c->st->ref_s, c->st->ref_c) * 180.0 / M_PI;
        double cb = 0, cr = 0;
        for (int x = 0; x < CVBS_STREAM_W; x += 2) { cb += c->st->uv[x] - 128.0; cr += c->st->uv[x + 1] - 128.0; }
        double hue = atan2(cr, cb) * 180.0 / M_PI;
        if (c->have_prev) {
            double d = remainder(ref - c->prev_ref, 360.0); c->dj2 += d * d; c->nj++;
            double h = remainder(hue - c->prev_hue, 360.0); c->dh2 += h * h; c->nh++;
        }
        c->prev_ref = ref; c->prev_hue = hue; c->have_prev = 1;
    }
}

static uint32_t rng = 1u;
static double gauss(void)
{
    double s = 0; for (int i = 0; i < 12; i++) { rng = rng * 1664525u + 1013904223u; s += (double)(rng >> 8) / 16777216.0; }
    return s - 6.0;
}
static double g_chroma = 0.5, g_burst = 1.0;
static double ntsc_ire(int h, double t, double wk)
{
    const double HL = 1e6 / (FSC * 2.0 / 455.0) / 2.0;
    int f2 = h >= 525, hh = f2 ? h - 525 : h;
    if (hh < 18) {
        if (hh < 6 || hh >= 12) return t < 2.3 ? -40.0 : 0.0;
        return t < HL - 4.7 ? -40.0 : 0.0;
    }
    int line_half = f2 ? (h - 525 + 1) % 2 : h % 2;
    double tl = line_half == 0 ? t : t + HL;
    if (tl < 4.7) return -40.0;
    if (tl >= 5.3 && tl < 7.8) return 20.0 * g_burst * sin(wk + M_PI);
    int line_in_field = (hh + (f2 ? 1 : 0)) / 2;
    if (line_in_field < 20 || tl < 9.5 || tl >= 62.1) return 0.0;
    int b = (int)((tl - 9.5) / (52.6 / 7.0)); if (b > 6) b = 6;
    return BARS[b].y + g_chroma * 0.5 * BARS[b].cpp * sin(wk + BARS[b].ph * M_PI / 180.0);
}

static void write_ppm(const ctx_t *c, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", CVBS_STREAM_W, c->img_rows);
    for (int r = 0; r < c->img_rows; r++)
        for (int x = 0; x < CVBS_STREAM_W; x++) {
            double Y = c->img_y[r][x], cb = c->img_uv[r][x & ~1] - 128.0, cr = c->img_uv[r][x | 1] - 128.0;
            double rgb[3] = { Y + 1.402 * cr, Y - 0.344 * cb - 0.714 * cr, Y + 1.772 * cb };
            for (int k = 0; k < 3; k++) fputc(rgb[k] < 0 ? 0 : rgb[k] > 255 ? 255 : (int)(rgb[k] + 0.5), f);
        }
    fclose(f);
}

static uint32_t g_w[0x100000];
static int8_t g_lut[FMK_LUT_SIZE];

int main(int argc, char **argv)
{
    int frames = 10, loops = 20; double ppm = 20.0, noise = 0.0; const char *iq = NULL, *ppm_out = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--ppm") && i + 1 < argc) ppm = atof(argv[++i]);
        else if (!strcmp(argv[i], "--noise") && i + 1 < argc) noise = atof(argv[++i]);
        else if (!strcmp(argv[i], "--chroma") && i + 1 < argc) g_chroma = atof(argv[++i]);
        else if (!strcmp(argv[i], "--burst") && i + 1 < argc) g_burst = atof(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) rng = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--iq") && i + 1 < argc) iq = argv[++i];
        else if (!strcmp(argv[i], "--loop") && i + 1 < argc) loops = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--ppm-out") && i + 1 < argc) ppm_out = argv[++i];
        else { fprintf(stderr, "usage: burst_ab [--frames N --ppm P --noise C --chroma S --burst B --seed N] "
                               "| [--iq FILE --loop N] [--ppm-out FILE]\n"); return 2; }
    }
    static cvbs_stream_t st;
    static ctx_t c;
    c.st = &st; c.synth = iq == NULL; c.img_field = -1;
    cvbs_stream_colour = 1u;
    cvbs_stream_init(&st, FS, on_line, &c);
    enum { BLK = 4096 };
    static int8_t blk[BLK];
    if (c.synth) {
        const double us = FS * 1e-6, HL = 1e6 / (FSC * 2.0 / 455.0) / 2.0 * us;
        const double wsc = 2.0 * M_PI * FSC * (1.0 + ppm * 1e-6) / (double)FS, e0 = 37.29;
        const uint64_t total = (uint64_t)(HL * 1050.0 * frames), warm = (uint64_t)(HL * 1050.0 * 2);
        uint64_t k = 0;
        while (k < total) {
            uint32_t n = 0;
            for (; n < BLK && k < total; n++, k++) {
                double hp = ((double)k - e0) / HL, ire = 0.0;
                if (hp >= 0) {
                    uint64_t hi = (uint64_t)hp;
                    ire = ntsc_ire((int)(hi % 1050u), (hp - (double)hi) * HL / us, wsc * (double)k);
                }
                long q = lround(-30.0 + ire + (noise > 0 ? noise * gauss() : 0.0));
                blk[n] = (int8_t)(q < -127 ? -127 : q > 127 ? 127 : q);
            }
            c.measure = k > warm;
            cvbs_stream_feed(&st, blk, n, k - n);
        }
    } else {
        FILE *f = fopen(iq, "rb");
        if (!f) { perror(iq); return 1; }
        uint32_t steps = (uint32_t)fread(g_w, 4, sizeof(g_w) / 4, f);
        fclose(f);
        fmk_lut_build(g_lut, 32768);
        fmk_state_t fs = { 0, 0, 0 };
        uint64_t si = 0;
        for (int l = 0; l < loops; l++) {
            c.measure = l > 0;                    /* the first pass is acquisition */
            for (uint32_t k = 0; k < steps; ) {
                uint32_t n = steps - k < BLK ? steps - k : BLK;
                fmk_one_block(&fs, g_w + k, n, 1u, blk, g_lut);
                cvbs_stream_feed(&st, blk, n, si);
                k += n; si += n;
            }
        }
    }
    if (ppm_out) write_ppm(&c, ppm_out);
    printf("mode %d rows %ld active %ld colour %.3f", CVS_BURST_PAIR, c.rows, c.act_rows,
           c.act_rows ? (double)c.colour_rows / (double)c.act_rows : 0.0);
    if (c.synth) {
        double me = 0, rms = 0, sat = 0; int nb = 0;
        for (int b = 1; b < 7; b++) {
            if (!c.n[b]) continue;
            double h = atan2(c.sum_cr[b] / c.n[b], c.sum_cb[b] / c.n[b]) * 180.0 / M_PI;
            double e = fabs(remainder(h - want_hue(b), 360.0));
            me = e > me ? e : me; rms += c.e2[b] / c.n[b]; sat += c.sat[b] / c.n[b]; nb++;
        }
        if (nb) printf(" | hue max|mean err| %.2f deg, per-row RMS %.2f deg, |Cb,Cr| %.1f codes", me, sqrt(rms / nb), sat / nb);
    } else if (c.nj) {
        printf(" | ref jitter %.2f deg RMS, row hue jitter %.2f deg RMS (%ld pairs)", sqrt(c.dj2 / c.nj),
               sqrt(c.dh2 / c.nh), c.nj);
    }
    printf("\n");
    return 0;
}
