// SPDX-License-Identifier: AGPL-3.0-or-later
#define _GNU_SOURCE
#include "figure.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define STEPS 24                /* points an edge, so that the fisheye's bending shows */
#define NEAR_MM 60.0            /* nearer than this to the lens: not drawn */

int figure_parse(const char *text, figure *out) {
    char kind[8];
    double a = 0, b = 0, c = 0, ahead = 0, right = 0, turn = 0;
    memset(out, 0, sizeof *out);
    const char *at = strchr(text, '@');
    if (!at || sscanf(at + 1, "%lf,%lf,%lf", &ahead, &right, &turn) < 1) return -1;
    int got = sscanf(text, "%7[a-z]:%lf:%lf:%lf", kind, &a, &b, &c);
    if (got < 3 || !(a > 0 && b > 0) || c < 0) return -1;
    if (!strcmp(kind, "gate")) out->kind = 'g';
    else if (!strcmp(kind, "box") && got == 4 && c > 0) out->kind = 'b';
    else return -1;
    out->w = a; out->h = b; out->depth = got == 4 ? c : 0;
    out->ahead = ahead; out->right = right; out->turn = turn;
    return 0;
}

/* room axes, from the card's middle: x right, y ahead along the floor, z up; to the sheet's (x right, y down the sheet, z into it) */
static void room_to_sheet(const figures *fs, const double room[3], double sheet[3]) {
    const double t = fs->tilt * M_PI / 180, half = 0.625 * fs->marker_mm;    /* the card: 10 cells, the square 8 */
    const double up = room[2] - half * sin(t);                               /* its middle stands that high */
    /* ahead (room y) on the sheet: (0, -cos t, sin t); up: (0, -sin t, -cos t) */
    sheet[0] = room[0];
    sheet[1] = -cos(t) * room[1] - sin(t) * up;
    sheet[2] = sin(t) * room[1] - cos(t) * up;
}

typedef struct { const figures *fs; const wg_pose *pose; double scale; const wg_lens *lens; const wg_canvas *c; uint32_t rgb; int drawn; } pen;

static void edge(pen *p, const double a[3], const double b[3]) {
    wg_bead run[STEPS + 1];
    int n = 0;
    const double widest = wg_lens_widest(p->lens);
    const wg_box all = { 0, 0, p->c->w, p->c->h };
    for (int i = 0; i <= STEPS; i++) {
        double room[3], sheet[3], cam[3], px[2];
        for (int j = 0; j < 3; j++) room[j] = a[j] + (b[j] - a[j]) * i / STEPS;
        room_to_sheet(p->fs, room, sheet);
        wg_turn(p->pose->turn, sheet, cam);
        for (int j = 0; j < 3; j++) cam[j] += p->pose->at[j] * p->scale;
        const double dist = sqrt(cam[0] * cam[0] + cam[1] * cam[1] + cam[2] * cam[2]);
        const int seen = dist > NEAR_MM && acos(cam[2] / dist) < widest;
        if (seen) {
            wg_lens_pixel(p->lens, cam, px);
            run[n++] = (wg_bead){ px[0], px[1], fmin(fmax(p->lens->fx * p->fs->tube_mm / dist, 1.5), 40) };
        }
        if ((!seen || i == STEPS) && n > 0) {
            if (n > 1) { wg_neon_tube(p->c, all, run, n, 0, p->rgb); p->drawn++; }
            n = 0;
        }
    }
}

static void place(const figure *f, double x, double y, double z, double out[3]) {
    const double t = f->turn * M_PI / 180;
    out[0] = f->right + cos(t) * x - sin(t) * y;
    out[1] = f->ahead + sin(t) * x + cos(t) * y;
    out[2] = z;
}

int figures_draw(const figures *fs, const wg_pose *pose, double assumed_mm, const wg_lens *lens, const wg_canvas *c, uint32_t rgb) {
    pen p = { fs, pose, fs->marker_mm / assumed_mm, lens, c, rgb, 0 };
    for (int k = 0; k < fs->n; k++) {
        const figure *f = &fs->f[k];
        const double r = fs->tube_mm, x = f->w / 2 + r, top = f->h + r;
        const int faces = f->kind == 'b' || f->depth > 0 ? 2 : 1;
        double v[2][4][3];      /* front and back: bottom left, top left, top right, bottom right */
        for (int s = 0; s < faces; s++) {
            const double y = s ? f->depth : 0;
            place(f, -x, y, 0, v[s][0]); place(f, -x, y, top, v[s][1]); place(f, x, y, top, v[s][2]); place(f, x, y, 0, v[s][3]);
            for (int e = 0; e < 3; e++) edge(&p, v[s][e], v[s][e + 1]);      /* a gate has no bar on the floor */
            if (f->kind == 'b') edge(&p, v[s][3], v[s][0]);
        }
        if (faces == 2)
            for (int e = 0; e < 4; e++)
                if (f->kind == 'b' || e == 1 || e == 2) edge(&p, v[0][e], v[1][e]);
    }
    return p.drawn;
}
