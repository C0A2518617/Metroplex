#!/usr/bin/env python3
"""Generate repeatable boundary textures. Requires the existing Pillow installation."""
from pathlib import Path
import random
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1] / 'assets_source/textures/buildings'
N = 256
rng = random.Random(5193)

# 0.8 m tile: four 0.20 m courses, with 0.40 m block modules.
im = Image.new('RGB', (N, N))
px = im.load()
tones = [[rng.randrange(-9, 10) for _ in range(3)] for _ in range(4)]
for y in range(N):
    row, yy = divmod(y, 64)
    for x in range(N):
        xx = (x + (64 if row % 2 else 0)) % N
        col = xx // 128
        noise = rng.randrange(-7, 8)
        joint = yy < 3 or xx % 128 < 3
        edge = yy == 3 or xx % 128 == 3
        value = (82 if joint else 124 if edge else 155 + tones[row][col]) + noise
        # The wall UV is ground anchored; the end of the tile meets the ground.
        dirt = max(0, 1 - (N - 1 - y) / (12 + (x * 17 % 14)))
        px[x, y] = tuple(max(0, min(255, int(v))) for v in
                         (value - 32*dirt, value - 27*dirt, value - 38*dirt - 3))
d = ImageDraw.Draw(im)
for row in range(4):
    for _ in range(7):
        x = rng.randrange(N)
        y = row * 64 + rng.choice((4, 59))
        d.line((x, y, min(N-1, x+rng.randrange(2, 8)), y+1), fill=(104, 103, 96), width=2)
im.save(ROOT / 'pg_fence_cb.png', optimize=True)

# 0.4 m tile: two square 0.2 m blocks per row, repeated vertically.
# Diamonds are concrete ribs; transparent openings form the surrounding pattern.
im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
for top in (0, 128):
    for left in (0, 128):
        c = left + 64
        d.rectangle((left, top, left+127, top+127), outline=(94, 94, 88, 255), width=5)
        d.rectangle((left+5, top+5, left+122, top+122), outline=(153, 153, 145, 255), width=9)
        d.polygon([(c, top+18), (left+110, top+64), (c, top+110), (left+18, top+64)], fill=(155, 155, 147, 255))
        d.polygon([(c, top+30), (left+98, top+64), (c, top+98), (left+30, top+64)], fill=(0, 0, 0, 0))
        d.rectangle((c-8, top+56, c+8, top+72), fill=(153, 153, 145, 255))
im.save(ROOT / 'pg_fence_openwork.png', optimize=True)

# Six 12 cm boards and 2 cm gaps per 0.84 m tile.
im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
px = im.load()
board_tones = [rng.randrange(-8, 9) for _ in range(6)]
for y in range(N):
    board, phase = divmod(y * 6, N)
    if phase < 219:
        for x in range(N):
            grain = rng.randrange(-3, 4) + ((y * 31 + y // 3) % 9 - 4)
            v = board_tones[board] + grain
            px[x, y] = (max(0, min(255, 135+v)), max(0, min(255, 92+v)), max(0, min(255, 55+v)), 255)
im.save(ROOT / 'pg_fence_slat.png', optimize=True)

# 0.8 m tile at 512px: 50 x 200 mm spacing and 4.7 mm wires.
mesh_n = 512
im = Image.new('RGBA', (mesh_n, mesh_n), (35, 38, 40, 0))
d = ImageDraw.Draw(im)
for x in range(0, mesh_n + 1, 32):
    d.rectangle((x-1, 0, x+1, mesh_n-1), fill=(35, 38, 40, 255))
for y in range(0, mesh_n + 1, 128):
    d.rectangle((0, y-1, mesh_n-1, y+1), fill=(35, 38, 40, 255))
im.save(ROOT / 'pg_fence_mesh.png', optimize=True)
