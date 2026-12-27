/*
 * gatereplay.c — Whoop Gates (quintin-online/tinkerglass-mod-whoopgates) on a recorded flight, on a computer.
 *
 * The goggles' own code finds the gates' AprilTags, follows them and draws the gates; this file only stands in
 * for the goggles' display: pictures come from a video file (grey, one byte a pixel, on stdin) instead of the
 * display's memory, and the gates go to stdout (BGRA, straight alpha) instead of the overlay layer. Nothing here
 * runs on, or talks to, the goggles.
 *
 *   gatereplay sheets GATES OUT.pdf           the pages to print, as the goggles make them; GATES as the mod's web page
 *                                            writes them, e.g. "A4 0 0 0 0;0 1 1 0;" (paper, then shape size colour side
 *                                            of each gate, as places in Whoop Gates' lists)
 *   gatereplay calibrate W H FPS LENS_OUT     frames of the calibration page in, the lens out (Whoop Gates' format)
 *   gatereplay fly W H FPS LENS [options]    frames of a flight in, overlay frames out, a CSV line a frame on stderr
 *                                            (depth_mm: the nearest marker along the camera's axis, not its distance)
 *       --search-every N   whole-picture search on every Nth frame only (default 1; the goggles' search is slower)
 *       --half             whole-picture searches at half size, as two of three are on the goggles
 *       --ahead MS         draw the gates as they will stand MS later (the goggles draw ahead of the panel)
 *       --figure SPEC      a 3D figure anchored to a hand-made card (repeat for more, up to 8); not in Whoop Gates:
 *                          "gate:W:H[:DEPTH]@AHEAD[,RIGHT[,TURN]]" or "box:W:H:DEPTH@AHEAD[,RIGHT[,TURN]]", mm on
 *                          the floor from the card's middle (ahead: away from where you stand when you read the card)
 *       --marker-mm S      the real card's black square side (default 160, Whoop Gates' printed one); Whoop Gates
 *                          takes every marker to be 160 mm, so its distances are scaled by S/160 here
 *       --card-tilt DEG    0: the card lies flat (default), 90: stands upright, between: leans back on its lower edge
 *       --anchor N         the marker the figures belong to (default: the first one seen)
 *       --no-gates         draw only the figures, not Whoop Gates' own gate beside each marker
 *     With --figure the CSV has three more columns: the anchor card's middle in the camera's axes, real mm.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <math.h>

#include "draw/neon.h"
#include "figure.h"
#include "fly/display/tubes.h"
#include "fly/follow/flight.h"
#include "fly/follow/follow.h"
#include "fly/follow/search.h"
#include "fly/run/cost.h"
#include "lens/calibrate.h"
#include "lens/keep.h"
#include "print/request.h"
#include "print/sheet.h"
#include "see/markers/find.h"
#include "see/picture/half.h"
#include "see/picture/panel.h"

/* ---- the stand-in for the display's memory (see/picture/panel.c on the goggles) ---------------------- */

struct wg_panel { const uint8_t *frame; int w, h; uint64_t number; };

wg_panel *wg_panel_open(void) { return calloc(1, sizeof(wg_panel)); }
void wg_panel_close(wg_panel *p) { free(p); }
int wg_panel_place(wg_panel *p) { (void)p; return 1; }

int wg_panel_look(wg_panel *p, wg_video *out) {
    if (!p->frame) return -1;
    *out = (wg_video){ p->w, p->h, p->w, p->h, p->w, p->number, 0, 0 };
    return 0;
}

int wg_panel_copy(wg_panel *p, const wg_video *v, int x, int y, int w, int h, uint8_t *to, int to_stride) {
    if (!p->frame || x < 0 || y < 0 || x + w > v->w || y + h > v->h) return -1;
    for (int r = 0; r < h; r++) memcpy(to + (size_t)r * (size_t)to_stride, p->frame + (size_t)(y + r) * (size_t)p->w + (size_t)x, (size_t)w);
    return 0;
}

int wg_panel_half(wg_panel *p, const wg_video *v, uint8_t *half) {
    if (!p->frame) return -1;
    wg_half(p->frame, p->w, v->w, v->h, half);
    return 0;
}

/* ---- frames ------------------------------------------------------------------------------------------- */

static int read_frame(uint8_t *to, size_t size) { return fread(to, 1, size, stdin) == size; }

static int usage(void) {
    fputs("usage: gatereplay sheets GATES OUT.pdf\n"
          "       gatereplay calibrate W H FPS LENS_OUT\n"
          "       gatereplay fly W H FPS LENS [--search-every N] [--half] [--ahead MS]\n"
          "                  [--figure SPEC]... [--marker-mm S] [--card-tilt DEG] [--anchor N] [--no-gates]\n", stderr);
    return 2;
}

/* ---- calibrate: as the goggles' Calibrate lens (src/calibrate.c), from a recording -------------------- */

static int calibrate(int w, int h, double fps, const char *lens_out) {
    static wg_calibration c;
    static const char *const TODO[] = { "show page", "closer", "further", "left", "right", "up", "down", "slower", "tilt", "taken" };
    uint8_t *frame = malloc((size_t)w * (size_t)h);
    wg_finder *finder = wg_finder_open(2);
    if (!frame || !finder) return 1;
    wg_calibration_begin(&c, w, h);
    int last = -1;
    for (long i = 0; read_frame(frame, (size_t)w * (size_t)h); i++) {
        wg_mark mark[64];
        const int64_t ms = (int64_t)(i * 1000.0 / fps);
        const int todo = wg_calibration_see(&c, mark, wg_find(finder, frame, w, h, w, mark, 64), ms);
        if (todo != last) fprintf(stderr, "frame %ld (%.2f s): %s, %d pictures kept\n", i, ms / 1000.0, TODO[todo], c.n);
        last = todo;
        if (todo != WG_TAKEN) continue;
        wg_lens lens;
        wg_fitted how;
        if (wg_calibration_lens(&c, &lens, &how) == 0) {
            fprintf(stderr, "lens %d x %d: %.1f %.1f %.1f %.1f %.4f %.4f, off by %.2f pixels, from %d pictures\n",
                    w, h, lens.fx, lens.fy, lens.cx, lens.cy, lens.k1, lens.k2, how.error, c.n);
            FILE *f = fopen(lens_out, "w");
            if (!f) { perror(lens_out); return 1; }
            fprintf(f, "%.17g %.17g %.17g %.17g %.17g %.17g %.17g %.17g\n", (double)w, (double)h, lens.fx, lens.fy, lens.cx, lens.cy, lens.k1, lens.k2);
            return fclose(f) != 0;
        }
        if (c.n == WG_VIEWS) { fputs("the pictures do not tell the lens: record the page again, slower and from more sides\n", stderr); return 1; }
    }
    fprintf(stderr, "the recording ended before the lens was known: %d pictures kept, parts seen %#x of %#x\n", c.n, c.seen, WG_ALL_PARTS);
    return 1;
}

/* ---- fly: as the goggles' Show gates (src/fly.c, draw_over) on every frame ----------------------------- */

static int lens_file(const char *path, double size[2], wg_lens *out) {
    char dir[4096];
    const char *slash = strrchr(path, '/');
    snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - path) : 1, slash ? path : ".");
    if (strcmp(slash ? slash + 1 : path, "lens")) { fprintf(stderr, "%s: the lens file has to be called lens (Whoop Gates' name)\n", path); return -1; }
    return wg_lens_load(dir, size, out) == 1 ? 0 : -1;
}

static int fly(int w, int h, double fps, const char *lens_path, int every, int half, int ahead, const figures *fs, int anchor, int gates_too) {
    static wg_flight flight;
    static wg_cost cost;
    double size[2];
    wg_lens saved, lens;
    if (lens_file(lens_path, size, &saved) < 0) { fprintf(stderr, "%s: no lens\n", lens_path); return 1; }
    if (wg_lens_scale(&saved, size[0], size[1], w, h, &lens) < 0) {
        fprintf(stderr, "the lens is for %g x %g, a picture of another shape than %d x %d: calibrate with this recording's size\n", size[0], size[1], w, h);
        return 1;
    }
    const size_t pixels = (size_t)w * (size_t)h;
    uint8_t *frame = malloc(pixels), *room = malloc(pixels), *small = malloc(pixels / 4 + 1);
    wg_canvas canvas = { calloc(pixels, 4), calloc((size_t)WG_TILES(w) * (size_t)WG_TILES(h), 1), w, h };
    wg_finder *finder = wg_finder_open(2), *searcher = wg_finder_open(2);
    wg_panel *panel = wg_panel_open();
    if (!frame || !room || !small || !canvas.px || !canvas.tiles || !finder || !searcher || !panel) return 1;
    wg_flight_begin(&flight, &lens, w, h);
    panel->frame = frame;
    panel->w = w;
    panel->h = h;
    fprintf(stderr, "frame,ms,searched,found,gates,depth_mm%s\n", fs->n ? ",card_x_mm,card_y_mm,card_z_mm" : "");
    long with_gate = 0, i;
    for (i = 0; read_frame(frame, pixels); i++) {
        const int64_t ms = (int64_t)(i * 1000.0 / fps);
        wg_video v;
        panel->number = (uint64_t)i;
        wg_panel_look(panel, &v);
        int searched = i % every == 0, found = 0;
        if (searched) {
            wg_mark mark[WG_MARKS];
            if (half) {
                wg_panel_half(panel, &v, small);
                found = wg_find_half(searcher, small, w / 2, h / 2, mark, WG_MARKS);
            } else found = wg_find(searcher, frame, w, h, w, mark, WG_MARKS);
            wg_flight_hint(&flight, mark, found, ms);
        }
        wg_follow(&flight, panel, &v, finder, room, ms, &cost);
        wg_canvas_wipe(&canvas);
        int gates = gates_too ? wg_tubes_draw(&flight, ms + ahead, &canvas, 0, 0) : 0;
        double nearest = 0, card[3] = { NAN, NAN, NAN };
        for (int k = 0; k < flight.n; k++) {
            wg_pose p;
            if (wg_track_at(&flight.track[flight.met[k]], ms, &p) == 0 && (nearest == 0 || p.at[2] < nearest)) nearest = p.at[2];
        }
        if (fs->n) {
            if (anchor == 0 && flight.n > 0) anchor = flight.met[0] + 1;
            wg_pose p;
            if (anchor > 0 && anchor <= TG_GATE_MAX && wg_track_at(&flight.track[anchor - 1], ms + ahead, &p) == 0) {
                gates += figures_draw(fs, &p, TG_GATE_MARKER_MM, &lens, &canvas, 0xff40ff60u) > 0;
                for (int j = 0; j < 3; j++) card[j] = p.at[j] * fs->marker_mm / TG_GATE_MARKER_MM;
            }
        }
        with_gate += gates > 0;
        fprintf(stderr, "%ld,%lld,%d,%d,%d,%.0f", i, (long long)ms, searched, found, gates, nearest);
        if (fs->n) fprintf(stderr, ",%.0f,%.0f,%.0f", card[0], card[1], card[2]);
        fputc('\n', stderr);
        if (fwrite(canvas.px, 4, pixels, stdout) != pixels) return 1;
    }
    fprintf(stderr, "# %ld frames, %ld with a gate\n", i, with_gate);
    return fflush(stdout) != 0;
}

/* ---- sheets: the PDF that Print gates saves on the goggles (src/print) ---------------------------------- */

static int sheets(const char *gates, const char *out) {
    static wg_course c;
    int paper;
    size_t n;
    if (wg_request_read(gates, &c, &paper) < 0) { fprintf(stderr, "not gates: %s\n", gates); return 2; }
    char *pdf = wg_sheets(&c, paper, &n);
    FILE *f = pdf ? fopen(out, "wb") : NULL;
    if (!f || fwrite(pdf, 1, n, f) != n || fclose(f)) { perror(out); return 1; }
    for (int i = 0; i < c.n; i++) fprintf(stderr, "gate %d: marker %d\n", i + 1, wg_course_marker(&c, i));
    fprintf(stderr, "%s: %d gates on %s, then the calibration page\n", out, c.n, wg_papers[paper]);
    free(pdf);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "sheets")) return sheets(argv[2], argv[3]);
    if (argc < 6) return usage();
    const int w = atoi(argv[2]), h = atoi(argv[3]);
    const double fps = atof(argv[4]);
    if (w < 16 || h < 16 || !(fps > 0)) return usage();
    if (!strcmp(argv[1], "calibrate")) return calibrate(w, h, fps, argv[5]);
    if (strcmp(argv[1], "fly")) return usage();
    int every = 1, half = 0, ahead = 0, anchor = 0, gates_too = 1;
    static figures fs = { TG_GATE_MARKER_MM, 0, 20, 0, { { 0 } } };
    for (int a = 6; a < argc; a++) {
        if (!strcmp(argv[a], "--search-every") && a + 1 < argc) every = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--half")) half = 1;
        else if (!strcmp(argv[a], "--ahead") && a + 1 < argc) ahead = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--figure") && a + 1 < argc && fs.n < FIGURES_MAX) {
            if (figure_parse(argv[++a], &fs.f[fs.n++]) < 0) { fprintf(stderr, "not a figure: %s\n", argv[a]); return 2; }
        } else if (!strcmp(argv[a], "--marker-mm") && a + 1 < argc) fs.marker_mm = atof(argv[++a]);
        else if (!strcmp(argv[a], "--card-tilt") && a + 1 < argc) fs.tilt = atof(argv[++a]);
        else if (!strcmp(argv[a], "--anchor") && a + 1 < argc) anchor = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--no-gates")) gates_too = 0;
        else return usage();
    }
    if (every < 1 || !(fs.marker_mm > 0) || fs.tilt < 0 || fs.tilt > 90 || anchor < 0) return usage();
    return fly(w, h, fps, argv[5], every, half, ahead, &fs, anchor, gates_too);
}
