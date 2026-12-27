/*
 * synth.c — a simulated fly-in at one gate's AprilTag, made with Whoop Gates' own test camera (test/camera/view.c):
 * grey frames on stdout, and the truth on stderr (frame, away_mm). Its lens is an ideal fisheye, so the lens file
 * for it is known exactly: see run_test.sh.
 *   synth W H FOV_DEG FRAMES MARKER
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "tg_whoopgates_contract.h"
#include "view.h"

int main(int argc, char **argv) {
    if (argc != 6) { fputs("usage: synth W H FOV_DEG FRAMES MARKER\n", stderr); return 2; }
    const view_camera cam = { atoi(argv[1]), atoi(argv[2]), atof(argv[3]), 0.6, 0.6, 3 };
    const int frames = atoi(argv[4]), marker = atoi(argv[5]);
    for (int i = 0; i < frames; i++) {
        const double t = (double)i / (frames - 1);
        const double away = 3000 - 2400 * t, aside = 12 * sin(2 * M_PI * t), turned = 25 * (1 - t);
        picture p = view_sheet(&cam, marker, TG_GATE_MARKER_MM, away, aside, turned, (unsigned)i + 1);
        if (fwrite(p.px, 1, (size_t)p.w * (size_t)p.h, stdout) != (size_t)p.w * (size_t)p.h) return 1;
        fprintf(stderr, "%d,%.0f\n", i, away);
        free(p.px);
    }
    return 0;
}
