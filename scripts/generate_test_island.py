#!/usr/bin/env python3
"""Generate the Metroplex test island: a synthetic 5 km x 5 km 1:1 DEM.

The shipped Japan DEM has ~1 km samples, so a 5 km window holds a handful of
cells and can never put a cliff, marsh, beach and mountain side by side. This
writes a replacement elevation file in the same MJPDEM1 format at ~2.4 m
spacing (2049 samples over 5 km), centred on the simulation origin, with
elevations in 0.1 m units (the header's reserved word carries mm per unit).

Run the game with:
    metroplex.exe --terrain=japan-full --japan-dem=<output> ...

Everything is deterministic (fixed seed). Outside the window the game treats
the sea as open ocean. Water exists only where the elevation is <= 0 m (the
1:1 map has no separate lakes), so lagoons and marsh channels are depressions
below sea level.

Feature layout (metres, x east / z north from the origin) is also written as
a bookmark list (test_island_bookmarks.json) for scripts/capture_test_island.ps1.
"""

from __future__ import annotations

import argparse
import json
import math
import pathlib
import struct

import numpy as np

MAGIC = b"MJPDEM1\0"
SIZE = 2049
EXTENT_M = 5000.0
UNIT_M = 0.1  # stored units are decimetres
# 5 km around Tokyo (139.76E, 35.68N): 90.4 km per degree of longitude there.
CENTER_LON, CENTER_LAT = 139.76, 35.68
LON_M, LAT_M = 111_320.0 * math.cos(math.radians(CENTER_LAT)), 110_540.0


def smooth(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def value_noise(rng: np.random.RandomState, cells: int) -> np.ndarray:
    """Smooth value noise in [-1, 1] over the whole grid with `cells` cells."""
    grid = rng.uniform(-1.0, 1.0, size=(cells + 3, cells + 3))
    coords = np.linspace(0.0, cells, SIZE, endpoint=False)
    i0 = np.floor(coords).astype(int)
    t = coords - i0
    t = t * t * (3.0 - 2.0 * t)
    rows = grid[i0 + 1][:, :] * (1 - t)[:, None] + grid[i0 + 2][:, :] * t[:, None]
    return rows[:, i0 + 1] * (1 - t)[None, :] + rows[:, i0 + 2] * t[None, :]


def fbm(rng: np.random.RandomState, base_cells: int, octaves: int, gain: float = 0.5) -> np.ndarray:
    total = np.zeros((SIZE, SIZE))
    amplitude, norm, cells = 1.0, 0.0, base_cells
    for _ in range(octaves):
        total += value_noise(rng, cells) * amplitude
        norm += amplitude
        amplitude *= gain
        cells *= 2
    return total / norm


def ridged(rng: np.random.RandomState, base_cells: int, octaves: int) -> np.ndarray:
    total = np.zeros((SIZE, SIZE))
    amplitude, norm, cells = 1.0, 0.0, base_cells
    for _ in range(octaves):
        n = 1.0 - np.abs(value_noise(rng, cells))
        total += n * n * amplitude
        norm += amplitude
        amplitude *= 0.5
        cells *= 2
    return total / norm


def build() -> tuple[np.ndarray, dict]:
    rng = np.random.RandomState(20261123)
    axis = np.linspace(-EXTENT_M / 2, EXTENT_M / 2, SIZE)
    x = axis[None, :].repeat(SIZE, 0)
    z = axis[::-1, None].repeat(SIZE, 1)  # row 0 is north
    r = np.hypot(x, z)
    theta = np.arctan2(z, x)

    coast_wobble = fbm(rng, 6, 5)
    # Irregular island radius; a bay bites into the north-east.
    radius = 1850.0 + 330.0 * coast_wobble + 220.0 * np.sin(3.0 * theta + 0.7)
    bay = np.exp(-(((x - 1500.0) / 260.0) ** 2 + ((z - 1100.0) / 340.0) ** 2))
    radius -= 520.0 * bay
    inland = radius - r  # metres inland of the coastline (negative at sea)

    height = np.zeros((SIZE, SIZE))
    micro = fbm(rng, 90, 4, 0.55)

    # --- Coast profiles by compass sector -------------------------------
    # West: sheer sea cliff, ~90 m within 30 m of the water.
    west = smooth(-2.6, -2.0, np.abs(theta)) if False else None  # placeholder for clarity
    west_w = np.exp(-(((np.abs(theta) - math.pi) / 0.62) ** 2))
    south_w = np.exp(-(((theta + math.pi / 2) / 0.55) ** 2))
    base = 0.0
    # Generic coast: moderate slope inland.
    generic = np.clip(inland, 0, None) * 0.22
    cliff = 95.0 * np.clip(inland / 26.0, 0, 1) ** 0.55 + np.clip(inland - 26.0, 0, None) * 0.05
    beach = np.minimum(np.clip(inland, 0, None) * 0.028, 6.5)
    beach += 2.0 * smooth(230.0, 330.0, inland) * (1 - smooth(330.0, 520.0, inland))  # dune ridge
    profile = generic * (1 - west_w) * (1 - south_w) + cliff * west_w + beach * south_w
    # Blend everything inland into a gentle interior plain.
    interior = 18.0 + 10.0 * np.clip(inland / 900.0, 0, 1)
    profile = np.where(inland > 0, np.minimum(profile + 0.0, 1e9), 0.0)
    # Sea deepens with distance from the coast (-2 m at the shore, -32 m offshore (matches the open-ocean bed outside the window)).
    height = np.where(inland > 0, np.maximum(profile, 0.0), -2.0 - 30.0 * smooth(0.0, 700.0, -inland))
    height += np.where(inland > 0, interior * smooth(120.0, 700.0, inland) * (1 - south_w * 0.85), 0.0)

    # --- Mountain (north-east skirt), ridged, with a gorge ----------------
    mx, mz, mr = 650.0, 750.0, 950.0
    md = np.hypot(x - mx, z - mz)
    cone = np.clip(1.0 - md / mr, 0.0, 1.0) ** 1.35
    ridge = ridged(rng, 5, 6)
    mountain = 1150.0 * cone * (0.55 + 0.75 * ridge)
    gorge_dir = np.array([-0.55, -0.83])
    gx = (x - mx) * gorge_dir[1] - (z - mz) * gorge_dir[0]
    gorge = np.exp(-((gx / 34.0) ** 2)) * np.clip(1.0 - md / (mr * 0.9), 0, 1)
    mountain -= 260.0 * gorge * cone
    height += np.where(inland > 40, mountain, 0.0)

    # --- Forested foothills (north-west) ---------------------------------
    hx, hz = -750.0, 900.0
    hd = np.hypot(x - hx, z - hz)
    hills = 210.0 * np.clip(1.0 - hd / 800.0, 0, 1) ** 1.2 * (0.6 + 0.8 * fbm(rng, 14, 5))
    height += np.where(inland > 20, hills, 0.0)

    # --- Meadow plateau (west-centre): flat top, steep-ish rim ------------
    px, pz, pr = -600.0, -150.0, 420.0
    pd = np.hypot(x - px, z - pz)
    plateau = 42.0 * smooth(pr, pr - 120.0, pd)
    height += np.where(inland > 60, plateau, 0.0)

    # --- Lagoon (east) with an inlet to the sea ---------------------------
    lx, lz, lr = 1100.0, -350.0, 280.0
    ld = np.hypot(x - lx, z - lz) / lr
    lagoon_depth = -9.0 * (1.0 - smooth(0.7, 1.15, ld))
    height = np.where(ld < 1.15, np.minimum(height, lagoon_depth + 14.0 * smooth(0.85, 1.15, ld)), height)
    # Inlet: a 40 m wide channel from the lagoon to the east coast.
    inlet = (np.abs(z - lz) < 22.0) & (x > lx) & (x < lx + 900.0)
    height = np.where(inlet & (inland > -50), np.minimum(height, -5.0), height)

    # --- Marsh (south-east): low flat ground cut by meandering channels ----
    sx, sz, sr = 850.0, -1250.0, 520.0
    sd = np.hypot(x - sx, z - sz)
    marsh_mask = smooth(sr, sr * 0.55, sd) * (inland > 25)
    meander = np.sin((x - sx) / 85.0 + 2.2 * np.sin((z - sz) / 140.0)) * 38.0
    channel = np.exp(-(((z - sz - meander * 1.4) / 9.0) ** 2))
    pools = smooth(0.62, 0.78, fbm(rng, 36, 3))
    marsh_h = 1.6 + 1.4 * np.clip(micro, -1, 1) + 0.5
    marsh_h = marsh_h - 4.5 * channel - 3.0 * pools * (1 + 0.5 * micro)
    height = np.where(marsh_mask > 0.02, height * (1 - marsh_mask) + marsh_h * marsh_mask, height)

    # --- Offshore sea stacks ------------------------------------------------
    for sxk, szk, sh in ((-2050.0, 700.0, 38.0), (-2150.0, 520.0, 24.0), (1900.0, -1500.0, 30.0),
                         (300.0, -2050.0, 18.0), (-1100.0, 1950.0, 44.0)):
        d = np.hypot(x - sxk, z - szk)
        reach = 34.0 + sh * 0.5
        stack = sh * np.clip(1.0 - d / reach, 0, 1) ** 0.6 - 2.0
        height = np.where(d < reach, np.maximum(height, stack), height)

    # --- Micro relief: stronger on rock and steep ground, quiet on flats ----
    gy, gx_ = np.gradient(height, EXTENT_M / (SIZE - 1))
    slope = np.hypot(gx_, gy)
    relief = 0.25 + 1.8 * smooth(0.12, 0.7, slope) + 0.9 * smooth(300.0, 900.0, height)
    height += np.where(height > 0.2, micro * relief + 0.35 * fbm(rng, 260, 2), 0.0)
    # Keep water bodies and channels as water after the micro relief.
    height = np.where(inland <= 0, np.minimum(height, -2.0), height)

    marks = {
        "mountain": (mx, mz), "gorge": (mx - 180.0, mz - 280.0), "foothills": (hx, hz),
        "plateau": (px, pz), "lagoon": (lx, lz), "marsh": (sx, sz),
        "west_cliff": (-1780.0, 0.0), "south_beach": (0.0, -1830.0),
        "north_coast": (-200.0, 1900.0), "east_bay": (1500.0, 1100.0),
        "sea_stacks": (-2050.0, 700.0), "interior": (100.0, -200.0),
    }
    return height, marks


def write(path: pathlib.Path, height: np.ndarray) -> None:
    half_lon = EXTENT_M / 2 / LON_M
    half_lat = EXTENT_M / 2 / LAT_M
    west, east = CENTER_LON - half_lon, CENTER_LON + half_lon
    south, north = CENTER_LAT - half_lat, CENTER_LAT + half_lat
    stored = np.clip(np.round(height / UNIT_M), -32767, 32767).astype("<i2")
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as out:
        out.write(MAGIC)
        out.write(struct.pack("<II", SIZE, SIZE))
        out.write(struct.pack("<dddd", west, south, east, north))
        out.write(struct.pack("<II", 8, int(UNIT_M * 1000)))
        out.write(stored.tobytes())


def ground_at(height: np.ndarray, x: float, z: float) -> float:
    col = int(round((x + EXTENT_M / 2) / EXTENT_M * (SIZE - 1)))
    row = int(round((EXTENT_M / 2 - z) / EXTENT_M * (SIZE - 1)))
    return max(float(height[row, col]), 0.0)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=pathlib.Path, default=pathlib.Path("out/test_island/test_island.mjp"))
    args = parser.parse_args()
    height, marks = build()
    write(args.output, height)
    land = float((height > 0).mean())
    meta = {
        "dem": str(args.output), "extent_m": EXTENT_M, "unit_m": UNIT_M,
        "land_fraction": round(land, 3), "max_height_m": round(float(height.max()), 1),
        "features": {k: {"x": v[0], "z": v[1], "ground": round(ground_at(height, v[0], v[1]), 1)}
                     for k, v in marks.items()},
    }
    (args.output.parent / "test_island_bookmarks.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    print(f"wrote {args.output} land={land:.2%} max={height.max():.0f} m min={height.min():.0f} m")


if __name__ == "__main__":
    main()
