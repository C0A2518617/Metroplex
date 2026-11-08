#!/usr/bin/env python3
"""Generate repeatable boundary textures. Requires the existing Pillow installation."""
from pathlib import Path
import random
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1] / 'assets_source/textures/buildings'
N = 256
rng = random.Random(5193)

# One tile represents 0.8 m: four 20 cm courses of 40 cm blocks.
im = Image.new('RGB', (N, N))
px = im.load()
tones = [[rng.randrange(-13, 14) for _ in range(3)] for _ in range(4)]
for y in range(N):
    row, yy = divmod(y, 64)
    for x in range(N):
        xx = (x + (64 if row % 2 else 0)) % N
        col = xx // 128
        noise = rng.randrange(-8, 9)
        joint = yy < 3 or xx % 128 < 3
        value = max(0, min(255, (90 if joint else 166 + tones[row][col]) + noise))
        px[x, y] = (value, value, max(0, value - 3))
d = ImageDraw.Draw(im)
for row in range(4):
    for _ in range(5):
        x = rng.randrange(N)
        y = row * 64 + rng.choice((4, 59))
        d.line((x, y, min(N-1, x+rng.randrange(2, 7)), y+1), fill=(113, 113, 108), width=2)
im.save(ROOT / 'pg_fence_cb.png', optimize=True)

# Patterned openwork tile with transparent diamond openings.
im = Image.new('RGBA', (N, N), (163, 164, 158, 255))
d = ImageDraw.Draw(im)
for cx in (64, 192):
    d.polygon([(cx, 28), (cx+42, 128), (cx, 228), (cx-42, 128)], fill=(0, 0, 0, 0))
d.rectangle((0, 0, 255, 9), fill=(100, 101, 97, 255))
d.rectangle((0, 246, 255, 255), fill=(100, 101, 97, 255))
im.save(ROOT / 'pg_fence_openwork.png', optimize=True)

# Six 12 cm boards and approximately 1.3 cm gaps per 0.8 m tile.
im = Image.new('RGBA', (N, N), (0, 0, 0, 0)); px = im.load()
for y in range(N):
    phase = (y * 6) % N
    for x in range(N):
        if phase < 225:
            grain = rng.randrange(-8, 9) + ((y * 31 + y // 3) % 13 - 6)
            px[x, y] = (max(0, min(255, 166+grain)), max(0, min(255, 122+grain)), max(0, min(255, 77+grain)), 255)
im.save(ROOT / 'pg_fence_slat.png', optimize=True)

im = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
for p in range(0, N, 32):
    d.line((p, 0, p, N), fill=(47, 49, 47, 255), width=3)
    d.line((0, p, N, p), fill=(47, 49, 47, 255), width=3)
im.save(ROOT / 'pg_fence_mesh.png', optimize=True)
