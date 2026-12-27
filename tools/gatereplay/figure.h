/*
 * figure.h — a 3D training figure (a gate with depth, or a box) standing in the room, anchored to one hand-made
 * AprilTag card that lies on the floor or leans on something. Drawn with Whoop Gates' neon tubes, through its lens.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef GATEREPLAY_FIGURE_H
#define GATEREPLAY_FIGURE_H

#include "draw/neon.h"
#include "lens/lens.h"
#include "see/markers/pose.h"

#define FIGURES_MAX 8

typedef struct {
    int kind;                   /* 'g': gate, 'b': box */
    double w, h, depth;         /* mm: inner width, height (from the floor), and depth front to back (gate: 0 = flat) */
    double ahead, right, turn;  /* mm beyond / right of the card's middle along the floor, degrees turned (left +) */
} figure;

typedef struct {
    double marker_mm;           /* the black square's side on the real card */
    double tilt;                /* degrees: 0 the card lies flat, 90 stands upright, between: leans back on its lower edge */
    double tube_mm;             /* the tube's radius in the room */
    int n;
    figure f[FIGURES_MAX];
} figures;

/* "gate:W:H[:DEPTH]@AHEAD[,RIGHT[,TURN]]" or "box:W:H:DEPTH@AHEAD[,RIGHT[,TURN]]", mm. 0, or -1: not understood. */
int figure_parse(const char *text, figure *out);

/* pose: the card as Whoop Gates found it, which takes the black square to be 160 mm (TG_GATE_MARKER_MM): its shift
 * is put right here for the real marker_mm. Returns how many tube pieces it drew. */
int figures_draw(const figures *fs, const wg_pose *pose, double assumed_mm, const wg_lens *lens, const wg_canvas *c, uint32_t rgb);

#endif
