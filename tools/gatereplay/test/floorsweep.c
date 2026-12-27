/*
 * floorsweep.c — how well Whoop Gates 0.2.4 finds a hand-made AprilTag lying flat on the floor (or leaning on a box),
 * and how far a 3D figure anchored to it lands from where it should be. One line of CSV per view on stdout.
 *
 * The picture is made here: an ideal equidistant fisheye (the model Whoop Gates' own test camera uses, so the lens
 * is known exactly and lens error is NOT part of this), a 16:9 picture whose corner-to-corner angle is FOV, a tag of
 * black tape on brown cardboard (luma 35 on 150) with one cell of bare cardboard around it, a darker floor, sideways
 * motion blur (a box of BLUR pixels, as a yaw turn smears the picture) and sensor noise. What it does NOT have:
 * video compression, uneven light, glare on the tape, a crooked hand-made grid, rolling shutter.
 *
 * Finding and pose are Whoop Gates' own (wg_find, wg_find_half, wg_pose_find, wg_mark_corners); the pose is taken from
 * the whole-picture find, or from the half-size one when only that found it (Whoop Gates searches both ways).
 *   floorsweep W H FOV_DEG CELL_MM CARD_TILT_DEG [MARKER]
 *   floorsweep W H FOV_DEG CELL_MM CARD_TILT_DEG MARKER HEIGHT_MM AWAY_MM PITCH_DEG BLUR_PX OUT.pgm   (one view, as a picture)
 *   floorsweep W H FOV_DEG CELL_MM CARD_TILT_DEG MARKER flight FRAMES        (a fly-in over the card: grey frames on
 *       stdout; on stderr the truth a frame: frame, then the card's middle in the camera's axes, mm, or nan when the
 *       whole black square is not in the picture)
 * view_angle_deg: between the line of sight to the card's middle and the card itself (90: seen face on, 0: edge on).
 * CARD_TILT_DEG: 0 lies flat, 90 stands upright, between: leans back, its lower edge on the floor.
 * Sweeps camera height, distance from the camera to the card's near edge (along the floor), camera pitch (up from level) and blur.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lens/lens.h"
#include "print/tag.h"
#include "see/markers/find.h"
#include "see/markers/pose.h"

#define CARD 150.0      /* brown cardboard */
#define TAPE 35.0       /* matte black tape */
#define FLOOR 95.0
#define WALL 125.0
#define SUB 2

static double rad(double d) { return d * M_PI / 180; }
static void cross(const double a[3], const double b[3], double o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}
static double dot3(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static uint64_t rng = 88172645463325252ull;
static double gauss(void) {
    double u, v, s;
    do {
        rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; u = (rng >> 11) * (2.0 / 9007199254740992.0) - 1;
        rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; v = (rng >> 11) * (2.0 / 9007199254740992.0) - 1;
        s = u * u + v * v;
    } while (s >= 1 || s == 0);
    return u * sqrt(-2 * log(s) / s);
}

/* The card: its middle at m (world, mm), its sheet axes ex (right), ey (down the sheet), ez (into it), all world. */
typedef struct { double m[3], ex[3], ey[3], ez[3], cell; int marker; } card;
/* The camera: at c, looking along f, its x right r and y down d (world). World: x right, y ahead, z up. */
typedef struct { double c[3], r[3], d[3], f[3]; } cam;

static void card_make(card *k, double tilt_deg, double cell, int marker) {
    const double t = rad(tilt_deg), half = 5 * cell;                    /* 8 cells of tag + 1 of cardboard each side */
    /* lower edge on the floor at y = 0; tilted back by tilt from flat (0) to upright (90), facing -y and up */
    k->ex[0] = 1; k->ex[1] = 0; k->ex[2] = 0;
    /* down the sheet: from its top (far / high) edge to its bottom (near / low) edge */
    k->ey[0] = 0; k->ey[1] = -cos(t); k->ey[2] = -sin(t);
    cross(k->ex, k->ey, k->ez);                                         /* into the card: down / away */
    for (int i = 0; i < 3; i++) k->m[i] = -half * k->ey[i];             /* lower edge at y = 0, z = 0 */
    k->cell = cell; k->marker = marker;
}

static void cam_make(cam *c, double x, double y, double z, double yaw_deg, double pitch_deg, double roll_deg) {
    const double yw = rad(yaw_deg), p = rad(pitch_deg), rl = rad(roll_deg);
    c->c[0] = x; c->c[1] = y; c->c[2] = z;
    c->f[0] = cos(p) * sin(yw); c->f[1] = cos(p) * cos(yw); c->f[2] = sin(p);
    double r0[3] = { cos(yw), -sin(yw), 0 }, d0[3];
    cross(c->f, r0, d0);
    for (int i = 0; i < 3; i++) { c->r[i] = cos(rl) * r0[i] - sin(rl) * d0[i]; }
    cross(c->f, c->r, c->d);
}

static double ink(const card *k, const double p[3]) {
    double q[3] = { p[0] - k->m[0], p[1] - k->m[1], p[2] - k->m[2] };
    const double u = dot3(q, k->ex), v = dot3(q, k->ey), half = 5 * k->cell;
    if (fabs(u) > half || fabs(v) > half) return -1;
    const int x = (int)floor(u / k->cell + 4), y = (int)floor(v / k->cell + 4);
    if (x < 0 || y < 0 || x >= WG_TAG_CELLS || y >= WG_TAG_CELLS) return CARD;
    return wg_tag_black(k->marker, y, x) ? TAPE : CARD;
}

static double shade(const card *k, const double o[3], const double dir[3]) {
    /* the card's plane */
    const double den = dot3(dir, k->ez);
    if (fabs(den) > 1e-9) {
        double q[3] = { k->m[0] - o[0], k->m[1] - o[1], k->m[2] - o[2] };
        const double t = dot3(q, k->ez) / den;
        if (t > 0) {
            double p[3] = { o[0] + t * dir[0], o[1] + t * dir[1], o[2] + t * dir[2] };
            const double v = ink(k, p);
            if (v >= 0) return v;
        }
    }
    return dir[2] < 0 ? FLOOR : WALL;
}

static void render(const card *k, const cam *c, const wg_lens *l, int w, int h, double blur, double noise, uint8_t *out) {
    float *lum = malloc(sizeof *lum * (size_t)w * (size_t)h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double s = 0;
            for (int j = 0; j < SUB * SUB; j++) {
                double px[2] = { x + (j % SUB + 0.5) / SUB, y + (j / SUB + 0.5) / SUB }, ray[3];
                if (wg_lens_ray(l, px, ray) < 0) { s += WALL; continue; }
                double dir[3];
                for (int i = 0; i < 3; i++) dir[i] = ray[0] * c->r[i] + ray[1] * c->d[i] + ray[2] * c->f[i];
                s += shade(k, c->c, dir);
            }
            lum[y * w + x] = (float)(s / (SUB * SUB));
        }
    const int n = (int)lround(blur);
    if (n > 1) {
        float *row = malloc(sizeof *row * (size_t)w);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                double s = 0;
                for (int i = 0; i < n; i++) { int xx = x + i - n / 2; xx = xx < 0 ? 0 : xx >= w ? w - 1 : xx; s += lum[y * w + xx]; }
                row[x] = (float)(s / n);
            }
            memcpy(lum + y * w, row, sizeof *row * (size_t)w);
        }
        free(row);
    }
    for (int i = 0; i < w * h; i++) {
        double v = lum[i] + noise * gauss();
        out[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5);
    }
    free(lum);
}

/* a world point in the camera's axes */
static void to_cam(const cam *c, const double p[3], double o[3]) {
    double q[3] = { p[0] - c->c[0], p[1] - c->c[1], p[2] - c->c[2] };
    o[0] = dot3(q, c->r); o[1] = dot3(q, c->d); o[2] = dot3(q, c->f);
}

/* the figure's test point: 1 m above the card's middle, straight up from the floor (world), as a sheet point */
static void figure_world(const card *k, double o[3]) { o[0] = k->m[0]; o[1] = k->m[1]; o[2] = k->m[2] + 1000; }

static int look(wg_finder *f, const uint8_t *im, int w, int h, int half, int marker, wg_mark *got) {
    wg_mark m[16];
    int n;
    if (half) {
        uint8_t *s = malloc((size_t)(w / 2) * (size_t)(h / 2));
        for (int y = 0; y < h / 2; y++)
            for (int x = 0; x < w / 2; x++) {
                const uint8_t *p = im + (size_t)(2 * y) * (size_t)w + 2 * x;
                s[y * (w / 2) + x] = (uint8_t)((p[0] + p[1] + p[w] + p[w + 1] + 2) / 4);
            }
        n = wg_find_half(f, s, w / 2, h / 2, m, 16);
        free(s);
    } else n = wg_find(f, im, w, h, w, m, 16);
    for (int i = 0; i < n; i++) if (m[i].number == marker) { *got = m[i]; return 1; }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 6) { fputs("usage: floorsweep W H FOV_DEG CELL_MM CARD_TILT_DEG [MARKER]\n", stderr); return 2; }
    const int w = atoi(argv[1]), h = atoi(argv[2]), marker = argc > 6 ? atoi(argv[6]) : 85;
    const double fov = atof(argv[3]), cell = atof(argv[4]), tilt = atof(argv[5]);
    const double per = rad(fov) / 2 / hypot(0.5 * w / h, 0.5);         /* radians a picture's height */
    const wg_lens lens = { h / per, h / per, w / 2.0, h / 2.0, 0, 0 };
    card k;
    card_make(&k, tilt, cell, marker);
    wg_finder *finder = wg_finder_open(2);
    uint8_t *im = malloc((size_t)w * (size_t)h);
    if (argc == 9 && !strcmp(argv[7], "flight")) {
        const int frames = atoi(argv[8]);
        for (int i = 0; i < frames; i++) {
            const double t = (double)i / (frames - 1);
            /* from 3.5 m before the card's near edge to 1 m past it, 0.6 m up, weaving and banking */
            const double y = -3500 + 4500 * t, x = 250 * sin(2 * M_PI * t), z = 600 + 100 * sin(3 * M_PI * t);
            const double yaw = -12 * cos(2 * M_PI * t), roll = -15 * cos(2 * M_PI * t), pitch = 5;
            cam c;
            cam_make(&c, x, y, z, yaw, pitch, roll);
            render(&k, &c, &lens, w, h, 0, 3, im);
            if (fwrite(im, 1, (size_t)w * (size_t)h, stdout) != (size_t)w * (size_t)h) return 1;
            double mc[3], sheet[4][2];
            int whole = 1;
            wg_mark_corners(0, 0, 8 * cell, sheet);
            for (int q = 0; q < 4; q++) {
                double wp[3], cp[3], px[2];
                for (int j = 0; j < 3; j++) wp[j] = k.m[j] + sheet[q][0] * k.ex[j] + sheet[q][1] * k.ey[j];
                to_cam(&c, wp, cp);
                wg_lens_pixel(&lens, cp, px);
                if (!(acos(cp[2] / sqrt(dot3(cp, cp))) < wg_lens_widest(&lens) && px[0] > 2 && px[0] < w - 2 && px[1] > 2 && px[1] < h - 2)) whole = 0;
            }
            to_cam(&c, k.m, mc);
            fprintf(stderr, "%d,%.1f,%.1f,%.1f,%d\n", i, mc[0], mc[1], mc[2], whole);
        }
        return 0;
    }
    if (argc == 12) {
        cam c;
        cam_make(&c, 150, -atof(argv[8]), atof(argv[7]), -3, atof(argv[9]), 0);
        render(&k, &c, &lens, w, h, atof(argv[10]), 3, im);
        wg_mark m;
        printf("found full %d, half %d\n", look(finder, im, w, h, 0, marker, &m), look(finder, im, w, h, 1, marker, &m));
        FILE *o = fopen(argv[11], "wb");
        if (!o) return 1;
        fprintf(o, "P5\n%d %d\n255\n", w, h);
        fwrite(im, 1, (size_t)w * (size_t)h, o);
        fclose(o);
        return 0;
    }
    static const double heights[] = { 300, 600, 1000, 1500 }, aways[] = { 500, 1000, 1500, 2000, 3000, 4000, 5000 };
    static const double pitches[] = { 0, 20 }, blurs[] = { 0, 4, 12, 30 };
    printf("fov,cell_mm,black_mm,card_mm,tilt,height_mm,away_mm,pitch,blur_px,in_view,tag_px,found_full,found_half,"
           "pos_err_pct,normal_err_deg,figure_err_mm,flip,view_angle_deg\n");
    for (unsigned a = 0; a < sizeof heights / sizeof *heights; a++)
        for (unsigned b = 0; b < sizeof aways / sizeof *aways; b++)
            for (unsigned p = 0; p < sizeof pitches / sizeof *pitches; p++) {
                const double hh = heights[a], away = aways[b], pitch = pitches[p];
                cam c;
                cam_make(&c, 150, -away, hh, -3, pitch, 0);                  /* a little to the side, nearly facing it */
                /* is the tag's middle in the picture, and how big is it there? */
                double mc[3], px[2], corners[4][2], sheet[4][2];
                to_cam(&c, k.m, mc);
                wg_lens_pixel(&lens, mc, px);
                (void)px;
                wg_mark_corners(0, 0, 8 * cell, sheet);
                double minx = 1e9, maxx = -1e9, miny = 1e9, maxy = -1e9;
                int in_view = 1;                                /* all four corners of the black square in the picture */
                for (int i = 0; i < 4; i++) {
                    double wp[3], cp[3];
                    for (int j = 0; j < 3; j++) wp[j] = k.m[j] + sheet[i][0] * k.ex[j] + sheet[i][1] * k.ey[j];
                    to_cam(&c, wp, cp);
                    wg_lens_pixel(&lens, cp, corners[i]);
                    const double ang = acos(cp[2] / sqrt(dot3(cp, cp)));
                    if (!(ang < wg_lens_widest(&lens) && corners[i][0] > 2 && corners[i][0] < w - 2 && corners[i][1] > 2 && corners[i][1] < h - 2)) in_view = 0;
                    minx = fmin(minx, corners[i][0]); maxx = fmax(maxx, corners[i][0]);
                    miny = fmin(miny, corners[i][1]); maxy = fmax(maxy, corners[i][1]);
                }
                const double tag_px = fmin(maxx - minx, maxy - miny);  /* its narrower extent, pixels */
                const double grazing = asin(fabs(dot3(mc, (double[3]){ dot3(k.ez, c.r), dot3(k.ez, c.d), dot3(k.ez, c.f) })) / sqrt(dot3(mc, mc))) * 180 / M_PI;
                for (unsigned q = 0; q < sizeof blurs / sizeof *blurs; q++) {
                    const double blur = blurs[q];
                    int full = 0, half = 0, flip = 0;
                    double pos = NAN, nerr = NAN, ferr = NAN;
                    wg_mark m = { 0 };
                    if (in_view) {
                        render(&k, &c, &lens, w, h, blur, 3, im);
                        wg_mark mf, mh;
                        half = look(finder, im, w, h, 1, marker, &mh);
                        full = look(finder, im, w, h, 0, marker, &mf);
                        m = full ? mf : mh;
                        if (full || half) {
                            wg_pose pose[2];
                            double err[2];
                            if (wg_pose_find(&lens, (const double(*)[2])sheet, (const double(*)[2])m.corner, 4, pose, err) == 0) {
                                double truth[3], z[3] = { 0, 0, 1 }, nz[3], tz[3], fw[3], ft[3], fs[3], fp[3];
                                to_cam(&c, k.m, truth);
                                double e[3] = { pose[0].at[0] - truth[0], pose[0].at[1] - truth[1], pose[0].at[2] - truth[2] };
                                pos = 100 * sqrt(dot3(e, e)) / sqrt(dot3(truth, truth));
                                wg_turn(pose[0].turn, z, nz);
                                tz[0] = dot3(k.ez, c.r); tz[1] = dot3(k.ez, c.d); tz[2] = dot3(k.ez, c.f);
                                double cs = dot3(nz, tz);
                                nerr = acos(cs > 1 ? 1 : cs < -1 ? -1 : cs) * 180 / M_PI;
                                /* the figure point: truth in camera axes, and as the found pose puts it */
                                figure_world(&k, fw);
                                to_cam(&c, fw, ft);
                                double q3[3] = { fw[0] - k.m[0], fw[1] - k.m[1], fw[2] - k.m[2] };
                                fs[0] = dot3(q3, k.ex); fs[1] = dot3(q3, k.ey); fs[2] = dot3(q3, k.ez);
                                wg_pose_point(&pose[0], fs, fp);
                                double fe[3] = { fp[0] - ft[0], fp[1] - ft[1], fp[2] - ft[2] };
                                ferr = sqrt(dot3(fe, fe));
                                flip = nerr > 20;      /* over 20 degrees: the other of the two answers */
                            }
                        }
                    }
                    printf("%.1f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%.1f,%d,%d,%.2f,%.2f,%.0f,%d,%.1f\n", fov, cell, 8 * cell, 10 * cell,
                           tilt, hh, away, pitch, blur, in_view, in_view ? tag_px : 0, full, half, pos, nerr, ferr, flip, grazing);
                    fflush(stdout);
                }
            }
    wg_finder_close(finder);
    free(im);
    return 0;
}
