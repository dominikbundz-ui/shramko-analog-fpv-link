"""What the goggles could afford instead of a SLAM: keeping the figure for a short while after the card is lost.
Three ways, measured against motion-capture truth (TUM-VI, EuRoC format), each started at the last card sighting:
  hold      the figure stays where the card put it on screen (nothing updates it),
  extrap    the camera's motion of the last 0.2 s before the card was lost goes on unchanged (the kind of guess
            Whoop Gates makes for up to 0.7 s),
  turn      the camera's turning is followed from the picture: corners tracked with Lucas-Kanade on a half-size
            picture, the turn between frames fitted to their directions through the fisheye (RANSAC), summed up;
            moving (not turning) is not seen, so it is left out.
For each, the error is the angle on screen between where the figure is drawn and where it truly is (figure FIGURE_M
ahead of the camera at the last sighting), after 0.25 to 5 s; for "turn" also how far its summed turn alone
is off (what is left of its error is the camera's movement, which it cannot see). Also the cost of "turn" a frame on this computer.
  short_hold.py SEQ_DIR [--map map.csv --images DIR] [--figure 1.5] [--step 2] [--essential]
Run with python3 -I. SPDX-License-Identifier: AGPL-3.0-or-later"""
import argparse
import os
import time

import cv2
import numpy as np


def q2R(w, x, y, z):
    n = np.sqrt(w * w + x * x + y * y + z * z)
    w, x, y, z = w / n, x / n, y / n, z / n
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def read_cam(path):
    lines, rows, intr, dist = open(path).read().splitlines(), [], None, None
    for i, ln in enumerate(lines):
        st = ln.strip()
        if st.startswith('T_cam_imu:') and not rows:
            for k in range(1, 5):
                rows.append([float(v) for v in lines[i + k].split('[', 1)[1].rstrip(' ]').split(',')])
        if st.startswith('intrinsics:') and intr is None:
            intr = [float(v) for v in st.split('[')[1].rstrip(']').split(',')]
        if st.startswith('distortion_coeffs:') and dist is None:
            txt = st.split('[')[1]
            j = i
            while ']' not in txt:
                j += 1
                txt += lines[j].strip()
            dist = [float(v) for v in txt.rstrip(']').split(',')]
    return np.array(rows), intr, dist


def kabsch(a, b):
    """the turn R with b ~ R a, for unit vectors in rows"""
    H = a.T @ b
    U, _, Vt = np.linalg.svd(H)
    D = np.diag([1, 1, np.sign(np.linalg.det(Vt.T @ U.T))])
    return Vt.T @ D @ U.T


def ransac_turn(a, b, rng, thr=np.radians(0.5), iters=60):
    best, inl = None, None
    n = len(a)
    for _ in range(iters):
        idx = rng.choice(n, 3, replace=False)
        R = kabsch(a[idx], b[idx])
        ok = np.einsum('ij,ij->i', a @ R.T, b) > np.cos(thr)
        if inl is None or ok.sum() > inl.sum():
            best, inl = R, ok
    if inl.sum() >= 8:
        best = kabsch(a[inl], b[inl])
    return best, inl.sum()


def angle(u, v):
    return np.degrees(np.arccos(np.clip(np.dot(u, v) / np.linalg.norm(u) / np.linalg.norm(v), -1, 1)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('seq')
    ap.add_argument('--map')
    ap.add_argument('--images')
    ap.add_argument('--figure', type=float, default=1.5)
    ap.add_argument('--step', type=float, default=2.0)
    ap.add_argument('--essential', action='store_true', help='fit turn and movement together (five-point)')
    o = ap.parse_args()
    rng = np.random.default_rng(1)
    T_c_i, intr, dist = read_cam(os.path.join(o.seq, 'dso', 'camchain.yaml'))
    T_i_c = np.linalg.inv(T_c_i)
    K = np.array([[intr[0], 0, intr[2]], [0, intr[1], intr[3]], [0, 0, 1]]) / 2
    K[2, 2] = 1
    D = np.array(dist)
    gt = np.loadtxt(os.path.join(o.seq, 'mav0', 'mocap0', 'data.csv'), delimiter=',', comments='#')
    if o.map:
        mp = np.loadtxt(o.map, delimiter=',', dtype=np.int64)
        new, old = mp[:, 0], mp[:, 1]
        imgdir = o.images
    else:
        old = np.loadtxt(os.path.join(o.seq, 'mav0', 'cam0', 'data.csv'), delimiter=',', comments='#', usecols=0,
                         dtype=np.int64)
        new = old
        imgdir = os.path.join(o.seq, 'mav0', 'cam0', 'data')
    secs = (new - new[0]) * 1e-9

    def truth(ns):
        k = np.searchsorted(gt[:, 0], ns)
        if k <= 0 or k >= len(gt) or gt[k, 0] - gt[k - 1, 0] > 2e7:
            return None
        a, b = gt[k - 1], gt[k]
        u = (ns - a[0]) / (b[0] - a[0])
        qb = b[4:8] * (1 if np.dot(a[4:8], b[4:8]) >= 0 else -1)
        T = np.eye(4)
        T[:3, :3], T[:3, 3] = q2R(*(a[4:8] * (1 - u) + qb * u)), a[1:4] * (1 - u) + b[1:4] * u
        Tc = T @ T_i_c
        return Tc[:3, :3], Tc[:3, 3]

    Tt = [truth(int(t)) for t in old]
    # frame-to-frame turn from the picture (camera axes: R_k = R_{k-1} @ dR_k)
    dR = [np.eye(3)]
    prev, pts, cost = None, None, []
    for i, t in enumerate(new):
        im = cv2.imread(os.path.join(imgdir, '%d.png' % t), cv2.IMREAD_GRAYSCALE)
        t0 = time.perf_counter()
        small = cv2.resize(im, (im.shape[1] // 2, im.shape[0] // 2), interpolation=cv2.INTER_AREA)
        R = np.eye(3)
        if prev is not None and pts is not None and len(pts) >= 8:
            nxt, st, _ = cv2.calcOpticalFlowPyrLK(prev, small, pts, None, winSize=(15, 15), maxLevel=3)
            good = st.ravel() == 1
            if good.sum() >= 8:
                a = cv2.fisheye.undistortPoints(pts[good].reshape(-1, 1, 2), K, D).reshape(-1, 2)
                b = cv2.fisheye.undistortPoints(nxt[good].reshape(-1, 1, 2), K, D).reshape(-1, 2)
                a = np.c_[a, np.ones(len(a))]
                b = np.c_[b, np.ones(len(b))]
                a /= np.linalg.norm(a, axis=1, keepdims=True)
                b /= np.linalg.norm(b, axis=1, keepdims=True)
                if o.essential and len(a) >= 12:
                    # turn and the direction of movement together (five-point RANSAC), so that moving is not
                    # taken for turning; only the turn is kept. Points far to the side (beyond ~78 deg) left out.
                    fw = (a[:, 2] > 0.2) & (b[:, 2] > 0.2)
                    pa, pb = a[fw, :2] / a[fw, 2:], b[fw, :2] / b[fw, 2:]
                    Rb = None
                    if len(pa) >= 12:
                        E, m = cv2.findEssentialMat(pa, pb, np.eye(3), cv2.RANSAC, 0.999, 1.5 / K[0, 0])
                        if E is not None and E.shape == (3, 3):
                            _, Re_, _, _ = cv2.recoverPose(E, pa, pb, np.eye(3), mask=m)
                            Rb = Re_
                    if Rb is None:
                        Rb, _ = ransac_turn(a, b, rng)
                else:
                    Rb, _ = ransac_turn(a, b, rng)   # b = Rb a : directions in the new camera from the old
                R = Rb.T                             # the new camera's axes in the old one's
        if i > 0:
            dR.append(R)
        pts = cv2.goodFeaturesToTrack(small, 150, 0.01, 8)
        prev = small
        cost.append(time.perf_counter() - t0)
    horizons = [0.25, 0.5, 0.7, 1, 2, 3, 5]
    res = {m: {h: [] for h in horizons} for m in ('hold', 'extrap', 'turn', 'turn_only')}
    s = secs[0] + 1
    while s < secs[-1] - 5:
        i0 = np.searchsorted(secs, s)
        s += o.step
        ib = np.searchsorted(secs, secs[i0] - 0.2)
        if Tt[i0] is None or Tt[ib] is None:
            continue
        R0, c0 = Tt[i0]
        P = c0 + R0 @ np.array([0, 0, o.figure])
        Rb_, cb = Tt[ib]
        dtb = secs[i0] - secs[ib]
        v = (c0 - cb) / dtb
        dRv = Rb_.T @ R0                              # turn over the last 0.2 s, camera axes
        ang = np.arccos(np.clip((np.trace(dRv) - 1) / 2, -1, 1))
        ax = np.array([dRv[2, 1] - dRv[1, 2], dRv[0, 2] - dRv[2, 0], dRv[1, 0] - dRv[0, 1]])
        ax = ax / np.linalg.norm(ax) if np.linalg.norm(ax) > 1e-12 else np.zeros(3)
        w = ax * ang / dtb
        Racc = np.eye(3)
        for j in range(i0 + 1, len(new)):
            Racc = Racc @ dR[j]
            dt = secs[j] - secs[i0]
            if dt > horizons[-1] + 0.05:
                break
            hz = [h for h in horizons if abs(dt - h) < 0.026]
            if not hz or Tt[j] is None:
                continue
            Rj, cj = Tt[j]
            p_true = Rj.T @ (P - cj)
            p0 = np.array([0, 0, o.figure])
            # hold: drawn where it was
            res['hold'][hz[0]].append(angle(p0, p_true))
            # extrap: constant turn rate and speed
            th = np.linalg.norm(w) * dt
            k_ = w / np.linalg.norm(w) if np.linalg.norm(w) > 1e-12 else np.zeros(3)
            Kx = np.array([[0, -k_[2], k_[1]], [k_[2], 0, -k_[0]], [-k_[1], k_[0], 0]])
            Re = R0 @ (np.eye(3) + np.sin(th) * Kx + (1 - np.cos(th)) * Kx @ Kx)
            ce = c0 + v * dt
            res['extrap'][hz[0]].append(angle(Re.T @ (P - ce), p_true))
            # turn: the picture's turn, no movement
            Rr = R0 @ Racc
            res['turn'][hz[0]].append(angle(Rr.T @ (P - c0), p_true))
            # how far the followed turn itself is off, moving left out of the question
            E = Racc.T @ (R0.T @ Rj)
            res['turn_only'][hz[0]].append(np.degrees(np.arccos(np.clip((np.trace(E) - 1) / 2, -1, 1))))
    print('figure %.1f m ahead; angle on screen between drawn and true figure, median / p90 (deg)' % o.figure)
    print('after |      hold       |     extrap      | turn (picture)  | its turn error alone')
    for h in horizons:
        print('%4.2f s | ' % h + ' | '.join('%6.1f / %6.1f' % (np.median(res[m][h]), np.percentile(res[m][h], 90))
                                       if res[m][h] else '      --       ' for m in ('hold', 'extrap', 'turn', 'turn_only')))
    print('turn tracking cost on this computer: %.1f ms a frame median (256x256 picture, 150 corners)' % (
        1000 * np.median(cost)))


if __name__ == '__main__':
    main()
