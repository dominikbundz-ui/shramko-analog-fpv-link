/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Host-only ctypes shim for click_gain.py: one cvbs_snap_t on the heap, its opts, and the fields the
 * measurement reads.  Built by click_gain.py into a temporary directory together with cvbs_snap.c. */
#include <stdlib.h>
#include "cvbs_snap.h"

cvbs_snap_t *shim_new(uint32_t opts)
{
    cvbs_snap_t *st = (cvbs_snap_t *)malloc(sizeof(cvbs_snap_t));
    if (!st) return NULL;
    cvbs_snap_init(st);
    st->opts = opts;
    return st;
}
void shim_free(cvbs_snap_t *st) { free(st); }
int shim_decode(cvbs_snap_t *st, const int16_t *iq, uint32_t n, uint32_t stride, uint32_t lane, uint32_t fs_hint)
{
    return cvbs_snap_decode_i16(st, iq, n, stride, lane, fs_hint);
}
const uint8_t *shim_luma(const cvbs_snap_t *st) { return st->luma; }
const uint32_t *shim_row_seq(const cvbs_snap_t *st) { return st->row_seq; }
uint32_t shim_seq(const cvbs_snap_t *st) { return st->seq; }
int shim_out_h(const cvbs_snap_t *st) { return st->out_h; }
uint32_t shim_clicks_pm(const cvbs_snap_t *st) { return st->clicks_pm; }
uint32_t shim_rejected(const cvbs_snap_t *st) { return st->lines_rejected; }
