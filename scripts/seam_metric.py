#!/usr/bin/env python3
"""Measure the brightness seam where resident terrain pages meet the overview.

Usage: seam_metric.py <representation.bmp> <depth.bmp> <final.bmp> [<final2.bmp> ...]

`representation.bmp` and `depth.bmp` are captures of the same pose with
`-TerrainDebug representation` (green = resident page, red = overview) and
`-TerrainDebug depth`. Each `final` is a normal capture of that pose (optionally
with an env toggle or another hour). For thin bands either side of the boundary
(8-30 px) the tool prints the mean brightness ratio inside/outside, in total, by
compass direction around the island and by distance (depth quintile).

1.00 means no seam. This is a diagnostic number, not a pass/fail test: it varies
with the scene (a distance-dependent seam shows as a trend across the bins).
"""
import sys

import numpy as np
from numpy.lib.stride_tricks import sliding_window_view as windows
from PIL import Image


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(float)


def erode(mask, k):
    return windows(np.pad(mask, k), (2 * k + 1, 2 * k + 1)).all(axis=(2, 3))


def dilate(mask, k):
    return windows(np.pad(mask, k), (2 * k + 1, 2 * k + 1)).any(axis=(2, 3))


def ratio(final, inside, outside):
    if inside.sum() < 300 or outside.sum() < 300:
        return None
    return round(float(final[inside].mean() / final[outside].mean()), 3)


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        sys.exit(2)
    rep = load(sys.argv[1])
    depth = load(sys.argv[2])[:, :, 1]
    resident = (rep[:, :, 1] > 150) & (rep[:, :, 0] < 120)
    overview = (rep[:, :, 0] > 150) & (rep[:, :, 1] < 120)
    if resident.sum() < 2000 or overview.sum() < 2000:
        print("no seam in view: need both resident (green) and overview (red) pixels")
        sys.exit(1)
    inside = erode(resident, 8) & ~erode(resident, 30)
    outside = erode(overview, 8) & dilate(resident, 30)
    ys, xs = np.nonzero(resident)
    cy, cx = ys.mean(), xs.mean()
    yy, xx = np.mgrid[0:resident.shape[0], 0:resident.shape[1]]
    angle = np.degrees(np.arctan2(yy - cy, xx - cx))
    sectors = {"right": (-45, 45), "bottom": (45, 135), "top": (-135, -45)}
    quintiles = np.percentile(depth[inside | outside], [0, 20, 40, 60, 80, 100])
    for path in sys.argv[3:]:
        final = load(path).mean(axis=2)
        row = {"all": ratio(final, inside, outside)}
        for name, (lo, hi) in sectors.items():
            sel = (angle >= lo) & (angle < hi)
            row[name] = ratio(final, inside & sel, outside & sel)
        wrap = (angle >= 135) | (angle < -135)
        row["left"] = ratio(final, inside & wrap, outside & wrap)
        bins = []
        for lo, hi in zip(quintiles[:-1], quintiles[1:]):
            sel = (depth >= lo) & (depth <= hi)
            bins.append(ratio(final, inside & sel, outside & sel))
        print(f"{path}\n  inside/outside: {row}\n  by distance (near->far): {bins}")


if __name__ == "__main__":
    main()
