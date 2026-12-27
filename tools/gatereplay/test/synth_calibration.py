"""A simulated recording of Whoop Gates' calibration page: the page moved slowly through every part of the
picture of an ideal fisheye (the same lens as Whoop Gates' test camera, view.c), turned now and then.
Grey frames on stdout. Run with python3 -I.
  synth_calibration.py PAGE.pgm W H FOV_DEG [PAGE_W_MM PAGE_H_MM [AWAY_MM]]   (default A4, 300 mm)
SPDX-License-Identifier: AGPL-3.0-or-later"""
import math
import sys

import numpy as np


def read_pgm(path):
    with open(path, "rb") as f:
        data = f.read()
    parts, pos = [], 0
    while len(parts) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b"#":
            pos = data.index(b"\n", pos)
            continue
        end = pos
        while not data[end:end + 1].isspace():
            end += 1
        parts.append(data[pos:end])
        pos = end
    w, h = int(parts[1]), int(parts[2])
    return np.frombuffer(data[pos + 1:pos + 1 + w * h], np.uint8).reshape(h, w)


def main():
    page, w, h, fov = read_pgm(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]), float(sys.argv[4])
    pw_mm, ph_mm = (float(sys.argv[5]), float(sys.argv[6])) if len(sys.argv) > 6 else (210.0, 297.0)
    away_mm = float(sys.argv[7]) if len(sys.argv) > 7 else 300.0
    per = math.radians(fov) / 2 / math.hypot(2 / 3, 1 / 2)
    paper = np.where(page > 128, 200.0, 40.0)
    ph, pw = paper.shape
    # rays of every pixel, 2 x 2 each
    sub = (np.arange(2) + 0.5) / 2
    xs = ((np.arange(w)[None, :, None, None] + sub[None, None, None, :]) / w - 0.5) * 4 / 3
    ys = (np.arange(h)[:, None, None, None] + sub[None, None, :, None]) / h - 0.5
    xs, ys = np.broadcast_arrays(xs, ys)
    r = np.hypot(xs, ys)
    k = np.where(r > 0, np.sin(r * per) / np.maximum(r, 1e-12), per)
    d = np.stack([xs * k, ys * k, np.cos(r * per)], -1)

    def ray(px, py):
        x, y = (px / w - 0.5) * 4 / 3, py / h - 0.5
        rr = math.hypot(x, y)
        kk = math.sin(rr * per) / rr if rr else per
        return np.array([x * kk, y * kk, math.cos(rr * per)])

    def frame(px, py, away, yaw, pitch):
        c = ray(px, py) * away
        z = c / np.linalg.norm(c)
        u = np.cross([0, 1, 0], z); u /= np.linalg.norm(u)
        v = np.cross(z, u)
        cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
        u, z = cy * u - sy * z, sy * u + cy * z
        v, z = cp * v - sp * z, sp * v + cp * z
        t = (c @ z) / np.maximum(d @ z, 1e-9)
        p = d * t[..., None] - c
        a, b = p @ u, p @ v
        col = ((a + pw_mm / 2) / pw_mm * pw).astype(int)
        row = ((b + ph_mm / 2) / ph_mm * ph).astype(int)
        inside = (t > 0) & (col >= 0) & (col < pw) & (row >= 0) & (row < ph)
        lum = np.where(inside, paper[np.clip(row, 0, ph - 1), np.clip(col, 0, pw - 1)], 110.0).mean(axis=(2, 3))
        lum += np.random.default_rng(int(px * 7 + py)).normal(0, 2, lum.shape)
        return np.clip(lum + 0.5, 0, 255).astype(np.uint8)

    stops = []
    for row in range(3):
        cols = range(4) if row % 2 == 0 else range(3, -1, -1)
        for col in cols:
            stops.append(((col + 0.5) * w / 4, (row + 0.5) * h / 3))
    stops += stops[::-1][1:]                     # and back, turned the other way
    tilts = [(0.35, 0.2), (-0.35, -0.2), (0.2, -0.35), (-0.2, 0.35)]
    out = sys.stdout.buffer
    for i, (a, b) in enumerate(zip(stops, stops[1:] + stops[-1:])):
        yaw, pitch = tilts[i % len(tilts)]
        steps = max(1, int(math.hypot(b[0] - a[0], b[1] - a[1]) / 1.5))
        for s in range(steps + 20):
            f = min(1.0, s / steps)
            out.write(frame(a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, away_mm, yaw, pitch).tobytes())


try:
    main()
except BrokenPipeError:      # the lens was found before the recording ended
    sys.stderr.close()
