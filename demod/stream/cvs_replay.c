/* SPDX-License-Identifier: AGPL-3.0-or-later
 * cvs_replay.c -- host replay of the streaming decoder (cvbs_stream.c) for offline measurements.
 * Part of shramko-analog-fpv-link. Not built for the goggles.
 *
 *   cvs_replay PH_FILE FS_HZ R7_BITS CHUNK [GAPS_FILE]
 *
 * PH_FILE   raw int8 FM phase steps, 127 codes = pi (the stream_ph.h payload), contiguous samples of the file
 * FS_HZ     sample rate
 * R7_BITS   cvbs_stream_r7 (decimal or 0x..): 0 = round-6 decoder, 64 = GAPW (v0.3.1 ring C), ...
 * CHUNK     samples per cvbs_stream_feed call (the output must not depend on it)
 * GAPS_FILE optional text file, one "file_sample dropped_samples" per line, ascending: before file sample
 *           `file_sample` the sample_index jumps by `dropped_samples` (a hole in the stream)
 *
 * Prints one line per decoded active line: "L sample_index row field flags [frac]" (frac: the line start's fraction
 * of a sample against sample_index, development decoder only), then "S key=value ..." with the
 * decoder's counters. sample_index is the decoder's absolute index (file sample + the holes before it).
 */
#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <stdint.h>
#include "cvbs_stream.h"

static cvbs_stream_t g_st;

static void on_line(void *ctx, int row, int field, const uint8_t *luma, uint64_t sync_index, uint32_t flags)
{
    (void)ctx;
    (void)luma;
#ifdef CVS_R7_TGFLY                                    /* not in the release v0.3.1 decoder */
    /* the line start to a fraction of a sample: sync_index is the decoder's e_fit rounded */
    const double e = g_st.e_fit;
    printf("L %llu %d %d %u %.4f\n", (unsigned long long)sync_index, row, field, flags, e - (double)(long long)(e + 0.5));
#else
    printf("L %llu %d %d %u\n", (unsigned long long)sync_index, row, field, flags);
#endif
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr, "usage: %s PH_FILE FS_HZ R7_BITS CHUNK [GAPS_FILE]\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    int8_t *ph = malloc((size_t)n + 1);
    if (!ph || fread(ph, 1, (size_t)n, f) != (size_t)n) { fprintf(stderr, "read failed\n"); return 1; }
    fclose(f);
    const uint32_t fs = (uint32_t)strtoul(argv[2], NULL, 0);
    cvbs_stream_r7 = (uint32_t)strtoul(argv[3], NULL, 0);
    long chunk = strtol(argv[4], NULL, 0);
    if (chunk < 1) chunk = 1;
    long gat[4096], glen[4096];
    int ng = 0;
    if (argc > 5) {
        FILE *g = fopen(argv[5], "r");
        if (!g) { perror(argv[5]); return 1; }
        while (ng < 4096 && fscanf(g, "%ld %ld", &gat[ng], &glen[ng]) == 2) ng++;
        fclose(g);
    }
    cvbs_stream_init(&g_st, fs, on_line, NULL);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    uint64_t extra = 0;
    int gi = 0;
    long i = 0;
    while (i < n) {
        while (gi < ng && gat[gi] <= i) extra += (uint64_t)glen[gi++];
        long end = i + chunk;
        if (end > n) end = n;
        if (gi < ng && gat[gi] < end) end = gat[gi];     /* a chunk never spans a hole */
        cvbs_stream_feed(&g_st, ph + i, (uint32_t)(end - i), (uint64_t)i + extra);
        i = end;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fprintf(stderr, "decode %.2f ns/sample\n", ((double)(t1.tv_sec - t0.tv_sec) * 1e9 + (double)(t1.tv_nsec - t0.tv_nsec)) / (double)n);
    cvbs_stream_stats_t s;
    cvbs_stream_get_stats(&g_st, &s);
    printf("S lines_out=%llu fields=%llu vsync_seen=%llu vsync_flywheel=%llu gaps=%llu noisy=%llu hlocks=%llu "
           "vrelocks=%llu vdrop=%llu hlost=%llu flywheel_lines=%llu L=%.4f locked=%u pal=%u\n",
           (unsigned long long)s.lines_out, (unsigned long long)s.fields, (unsigned long long)s.vsync_seen,
           (unsigned long long)s.vsync_missed_flywheel, (unsigned long long)s.gaps, (unsigned long long)s.lines_noisy,
           (unsigned long long)s.hlocks, (unsigned long long)s.vrelocks, (unsigned long long)s.vdrop,
           (unsigned long long)s.hlost, (unsigned long long)s.flywheel_lines, (double)s.line_samples_mean,
           s.locked, s.is_pal);
#ifdef CVS_R7_TGFLY                                    /* not in the release v0.3.1 decoder */
    printf("S tg_rephase=%llu tg_giveup=%llu tg_vreject=%llu edge_miss=%llu\n", (unsigned long long)g_st.s_tg_rephase,
           (unsigned long long)g_st.s_tg_giveup, (unsigned long long)g_st.s_tg_vreject, (unsigned long long)g_st.s_edge_miss);
    printf("S tg_own=%llu tg_vert=%llu\n", (unsigned long long)g_st.s_tg_own, (unsigned long long)g_st.s_tg_vert);
#endif
    free(ph);
    return 0;
}
