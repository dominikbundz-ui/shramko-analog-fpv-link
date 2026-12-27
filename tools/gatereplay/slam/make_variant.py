"""Makes a harder copy of a TUM-VI (EuRoC-format) camera sequence, to stand in for a whoop's faster flight:
every SPEED-th frame, its time divided by SPEED (so the camera moves SPEED times faster than it was carried),
and optionally a motion blur that follows the camera's own turning from the motion-capture truth.
Blur length on the picture's middle = turn rate x EXPOSURE x focal length (pixels a radian), along the direction
the picture moves; the turn rate is the sped-up one. Images in an existing folder are only read.
  make_variant.py SEQ_DIR OUT_DIR SPEED EXPOSURE_S        (EXPOSURE_S 0: no blur)
Writes OUT_DIR/data/<new ns>.png, OUT_DIR/times.txt (for ORB-SLAM3's mono_tum_vi), OUT_DIR/map.csv (new ns, old ns),
OUT_DIR/blur.csv (new ns, blur px). Run with python3 -I. SPDX-License-Identifier: AGPL-3.0-or-later"""
import csv
import math
import os
import sys

import cv2
import numpy as np


def quat_to_R(w, x, y, z):
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def read_camchain(path):
    """T_cam_imu of cam0 and its focal length, from the dso/camchain.yaml that TUM-VI ships (no yaml module needed)."""
    rows, fx, lines = [], None, open(path).read().splitlines()
    for i, ln in enumerate(lines):
        if ln.strip().startswith('T_cam_imu:') and not rows:
            for k in range(1, 5):
                rows.append([float(v) for v in lines[i + k].split('[', 1)[1].rstrip(' ]').split(',')])  # keep the signs
        if ln.strip().startswith('intrinsics:') and fx is None:
            fx = float(ln.split('[')[1].split(',')[0])
    return np.array(rows), fx


def main():
    seq, out, speed, exposure = sys.argv[1], sys.argv[2], int(sys.argv[3]), float(sys.argv[4])
    T_c_i, f = read_camchain(os.path.join(seq, 'dso', 'camchain.yaml'))
    R_c_i = T_c_i[:3, :3]
    gt = np.loadtxt(os.path.join(seq, 'mav0', 'mocap0', 'data.csv'), delimiter=',', comments='#')
    frames = [r for r in csv.reader(open(os.path.join(seq, 'mav0', 'cam0', 'data.csv'))) if not r[0].startswith('#')]
    os.makedirs(os.path.join(out, 'data'), exist_ok=True)
    t0 = int(frames[0][0])
    kept = frames[::speed]
    with open(os.path.join(out, 'times.txt'), 'w') as tf, open(os.path.join(out, 'map.csv'), 'w') as mf, \
            open(os.path.join(out, 'blur.csv'), 'w') as bf:
        for r in kept:
            old = int(r[0])
            new = t0 + (old - t0) // speed
            src = os.path.join(seq, 'mav0', 'cam0', 'data', r[1].strip())
            dst = os.path.join(out, 'data', '%d.png' % new)
            blur = 0.0
            if exposure > 0:
                # the body's turn rate at that moment, from two truth poses 10 ms apart, in the camera's axes
                k = np.searchsorted(gt[:, 0], old)
                if 1 <= k < len(gt) - 1:
                    a, b = gt[k - 1], gt[k + 1]
                    Ra, Rb = quat_to_R(*a[4:8]), quat_to_R(*b[4:8])
                    dR = Ra.T @ Rb
                    ang = math.acos(max(-1.0, min(1.0, (np.trace(dR) - 1) / 2)))
                    axis = np.array([dR[2, 1] - dR[1, 2], dR[0, 2] - dR[2, 0], dR[1, 0] - dR[0, 1]])
                    n = np.linalg.norm(axis)
                    w_i = axis / n * ang / ((b[0] - a[0]) * 1e-9) if n > 1e-12 else np.zeros(3)
                    w_c = R_c_i @ w_i * speed
                    # a turn about the camera's y axis moves the middle of the picture along x, about x along y
                    vx, vy = w_c[1] * f * exposure, -w_c[0] * f * exposure
                    blur = math.hypot(vx, vy)
                    img = cv2.imread(src, cv2.IMREAD_GRAYSCALE)
                    if blur >= 1.5:
                        L = int(math.ceil(blur)) | 1
                        kern = np.zeros((L, L), np.float32)
                        c = L // 2
                        cv2.line(kern, (int(round(c - vx / 2)), int(round(c - vy / 2))),
                                 (int(round(c + vx / 2)), int(round(c + vy / 2))), 1.0, 1)
                        kern /= kern.sum()
                        img = cv2.filter2D(img, -1, kern, borderType=cv2.BORDER_REPLICATE)
                    cv2.imwrite(dst, img)
            else:
                if not os.path.exists(dst):
                    os.symlink(os.path.abspath(src), dst)
            tf.write('%d\n' % new)
            mf.write('%d,%d\n' % (new, old))
            bf.write('%d,%.2f\n' % (new, blur))
    print('%d frames, speed x%d, exposure %.4f s' % (len(kept), speed, exposure))


if __name__ == '__main__':
    main()
