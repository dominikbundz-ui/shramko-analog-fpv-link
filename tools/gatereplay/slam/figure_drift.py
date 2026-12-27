"""How far a virtual figure drifts once the card that anchors it is out of sight, when a monocular SLAM keeps the
camera's pose in between. Measured against motion-capture truth (TUM-VI, EuRoC format), not against a simulation.

The card is emulated: during a window of WINDOW_S seconds the camera "sees the card", which here means it gets the
TRUE camera pose with the error a card would add (position noise POS_PCT % of the distance to the figure, angle
noise ANG_DEG). From the SLAM poses in that window and those card poses a similarity (scale, turn, shift) is fitted
that puts the SLAM map into the room. After the window only SLAM is used. The figure is a point FIGURE_M metres in
front of the camera at the window's end (where it was being looked at). For every later frame the figure is placed
from the SLAM pose and compared with where it truly is, in the camera's own axes:
  err_cm   distance between the two,
  err_deg  angle between the two directions from the camera (what the eye sees as the figure sliding on screen),
and a frame with no SLAM pose counts as "figure not shown". Windows start every STEP_S seconds over the sequence.
  figure_drift.py SEQ_DIR SLAM_TRAJ [--map map.csv] [--window 2] [--step 2] [--figure 1.5] [--pos-pct 1]
                  [--ang-deg 0.5] [--seed 1] [--speed 1] [--csv OUT.csv]
SLAM_TRAJ: ORB-SLAM3's SaveTrajectoryEuRoC output (ns tx ty tz qx qy qz qw: the camera in its map).
--map: from make_variant.py, to turn a sped-up copy's times back into the recording's. Times in the report are the
sped-up ones (seconds of "flight"). Run with python3 -I. SPDX-License-Identifier: AGPL-3.0-or-later"""
import argparse
import os

import numpy as np


def q2R(w, x, y, z):
    n = np.sqrt(w * w + x * x + y * y + z * z)
    w, x, y, z = w / n, x / n, y / n, z / n
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def read_T_cam_imu(path):
    lines, rows = open(path).read().splitlines(), []
    for i, ln in enumerate(lines):
        if ln.strip().startswith('T_cam_imu:'):
            for k in range(1, 5):
                rows.append([float(v) for v in lines[i + k].split('[', 1)[1].rstrip(' ]').split(',')])  # keep the signs
            break
    return np.array(rows)


def rot_small(rng, deg):
    """a random turn whose angle is normal with sd deg about a random axis"""
    a = rng.normal(0, np.radians(deg))
    v = rng.normal(size=3)
    v /= np.linalg.norm(v)
    K = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K


def project_rot(M):
    U, _, Vt = np.linalg.svd(M)
    D = np.diag([1, 1, np.sign(np.linalg.det(U @ Vt))])
    return U @ D @ Vt


def fit_sim3(Rs, cs, Rm, cm):
    """scale s, turn R, shift t with  R_room = R R_slam  and  c_room = s R c_slam + t ; turn from the orientations
    (they need no baseline), scale from the spread of positions about their means (needs the camera to move)."""
    R = project_rot(sum(Rm[i] @ Rs[i].T for i in range(len(Rs))))
    a, b = cs - cs.mean(0), cm - cm.mean(0)
    den = np.sum((a @ R.T) ** 2)
    s = float(np.sum((a @ R.T) * b) / den) if den > 1e-12 else np.nan
    t = cm.mean(0) - s * R @ cs.mean(0)
    spread = float(np.sqrt(np.mean(np.sum(b ** 2, 1))))
    return s, R, t, spread


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('seq')
    ap.add_argument('traj')
    ap.add_argument('--map')
    ap.add_argument('--window', type=float, default=2.0)
    ap.add_argument('--step', type=float, default=2.0)
    ap.add_argument('--figure', type=float, default=1.5)
    ap.add_argument('--pos-pct', type=float, default=1.0)
    ap.add_argument('--ang-deg', type=float, default=0.5)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--csv')
    o = ap.parse_args()
    rng = np.random.default_rng(o.seed)

    T_c_i = read_T_cam_imu(os.path.join(o.seq, 'dso', 'camchain.yaml'))
    T_i_c = np.linalg.inv(T_c_i)
    gt = np.loadtxt(os.path.join(o.seq, 'mav0', 'mocap0', 'data.csv'), delimiter=',', comments='#')
    frames = np.loadtxt(os.path.join(o.seq, 'mav0', 'cam0', 'data.csv'), delimiter=',', comments='#',
                        usecols=0, dtype=np.int64)
    if o.map:
        mp = np.loadtxt(o.map, delimiter=',', dtype=np.int64)
        new2old = dict(zip(mp[:, 0], mp[:, 1]))
        frames_new = mp[:, 0]
    else:
        new2old = {int(t): int(t) for t in frames}
        frames_new = frames
    tr = np.loadtxt(o.traj)
    slam = {}
    # the trajectory's times went through a double: match each to the nearest frame, within 1 ms
    fr_sorted = np.sort(np.array([int(t) for t in frames_new], dtype=np.int64))
    for r in tr:
        ts = r[0] if r[0] > 1e12 else r[0] * 1e9
        k = int(np.clip(np.searchsorted(fr_sorted, ts), 1, len(fr_sorted) - 1))
        best = fr_sorted[k] if abs(fr_sorted[k] - ts) < abs(fr_sorted[k - 1] - ts) else fr_sorted[k - 1]
        if abs(best - ts) < 1e6:
            slam[int(best)] = (q2R(r[7], r[4], r[5], r[6]), r[1:4].copy())

    def truth(old_ns):
        k = np.searchsorted(gt[:, 0], old_ns)
        if k <= 0 or k >= len(gt):
            return None
        a, b = gt[k - 1], gt[k]
        if b[0] - a[0] > 2e7:
            return None
        u = (old_ns - a[0]) / (b[0] - a[0])
        p = a[1:4] * (1 - u) + b[1:4] * u
        qa, qb = a[4:8], b[4:8] * (1 if np.dot(a[4:8], b[4:8]) >= 0 else -1)
        q = qa * (1 - u) + qb * u
        T = np.eye(4)
        T[:3, :3], T[:3, 3] = q2R(*q), p
        Tc = T @ T_i_c
        return Tc[:3, :3], Tc[:3, 3]

    times = np.array([int(t) for t in frames_new])
    secs = (times - times[0]) * 1e-9
    T_true = [truth(new2old[int(t)]) for t in times]
    have_gt = np.array([x is not None for x in T_true])
    have_slam = np.array([int(t) in slam for t in times])

    # the best case: one similarity fitted to the whole run (how consistent the SLAM map is in itself)
    idx = np.where(have_gt & have_slam)[0]
    Rs = [slam[int(times[i])][0] for i in idx]
    cs = np.array([slam[int(times[i])][1] for i in idx])
    Rm = [T_true[i][0] for i in idx]
    cm = np.array([T_true[i][1] for i in idx])
    s, R, t, _ = fit_sim3(Rs, cs, Rm, cm)
    ate = np.sqrt(np.mean(np.sum((cs @ R.T * s + t - cm) ** 2, 1)))
    print('frames %d, with truth %d, with a SLAM pose %d (%.1f %%); whole-run fit: ATE %.1f cm' % (
        len(times), have_gt.sum(), (have_gt & have_slam).sum(), 100 * (have_gt & have_slam).sum() / have_gt.sum(),
        100 * ate))

    horizons = [0.5, 1, 2, 3, 5, 10, 20, 30]
    rows = []
    start = secs[0]
    while start + o.window < secs[-1]:
        win = np.where((secs >= start) & (secs < start + o.window) & have_gt & have_slam)[0]
        end_i = np.searchsorted(secs, start + o.window)
        start += o.step
        if len(win) < 5 or end_i >= len(times) or T_true[end_i - 1] is None:
            continue
        # where the figure is: in front of the camera as the card was last seen
        Rl, cl = T_true[end_i - 1]
        P = cl + Rl @ np.array([0, 0, o.figure])
        Rs = [slam[int(times[i])][0] for i in win]
        cs = np.array([slam[int(times[i])][1] for i in win])
        Rm, cm = [], []
        for i in win:
            Rt, ct = T_true[i]
            dist = np.linalg.norm(P - ct)
            Rm.append(rot_small(rng, o.ang_deg) @ Rt)
            cm.append(ct + rng.normal(0, o.pos_pct / 100 * dist / np.sqrt(3), 3))
        s, R, t, spread = fit_sim3(Rs, cs, Rm, np.array(cm))
        if not np.isfinite(s) or s <= 0:
            continue
        t_end = secs[end_i - 1]
        for j in range(end_i, len(times)):
            dt = secs[j] - t_end
            if dt > horizons[-1] + 0.01:
                break
            if T_true[j] is None:
                continue
            Rt, ct = T_true[j]
            p_true = Rt.T @ (P - ct)
            if int(times[j]) in slam:
                Rsl, csl = slam[int(times[j])]
                Re, ce = R @ Rsl, s * R @ csl + t
                p_est = Re.T @ (P - ce)
                err_cm = 100 * np.linalg.norm(p_est - p_true)
                cosang = np.dot(p_est, p_true) / (np.linalg.norm(p_est) * np.linalg.norm(p_true))
                err_deg = np.degrees(np.arccos(np.clip(cosang, -1, 1)))
                shown = 1
            else:
                err_cm = err_deg = np.nan
                shown = 0
            rows.append((t_end, dt, shown, err_cm, err_deg, spread, s))
    rows = np.array(rows)
    if rows.ndim != 2:
        print('no card window had enough SLAM poses')
        return
    print('%d card windows of %.1f s (every %.1f s), figure %.1f m ahead; card noise %.1f %% / %.1f deg' % (
        len(np.unique(rows[:, 0])), o.window, o.step, o.figure, o.pos_pct, o.ang_deg))
    print('after card lost |  shown  | err cm median / p90 | err deg median / p90')
    for hz in horizons:
        sel = np.abs(rows[:, 1] - hz) <= 0.15 if hz < 2 else np.abs(rows[:, 1] - hz) <= 0.25
        r = rows[sel]
        if len(r) == 0:
            continue
        sh = r[r[:, 2] == 1]
        if len(sh) == 0:
            print('%6.1f s         | %5.1f %% |' % (hz, 0))
            continue
        print('%6.1f s         | %5.1f %% | %6.1f / %6.1f      | %5.2f / %5.2f' % (
            hz, 100 * r[:, 2].mean(), np.median(sh[:, 3]), np.percentile(sh[:, 3], 90),
            np.median(sh[:, 4]), np.percentile(sh[:, 4], 90)))
    if o.csv:
        np.savetxt(o.csv, rows, delimiter=',', fmt='%.4f',
                   header='window_end_s,after_s,shown,err_cm,err_deg,card_spread_m,scale', comments='')


if __name__ == '__main__':
    main()
