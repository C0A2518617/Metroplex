#!/usr/bin/env python3
"""Generate repeatable boundary textures. Requires the existing Pillow installation."""
from pathlib import Path
import random
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1] / 'assets_source/textures/buildings'
N = 256
rng = random.Random(5193)

# 0.8 m repeat: two 0.4 m modules by four 0.2 m courses.
im = Image.new('RGB', (N, N))
px = im.load()
tones = [[-12, -14] if row in (1, 2) else [2, -3] for row in range(4)]
streaks = [(rng.randrange(N), rng.randrange(10, 55), rng.randrange(2, 6)) for _ in range(24)]
for y in range(N):
    row, yy = divmod(y, 64)
    for x in range(N):
        xx = (x + (64 if row % 2 else 0)) % N
        col, bx = divmod(xx, 128)
        grain = rng.randrange(-11, 12) + rng.choice((0, 0, 0, -9, 3))
        if yy < 3 or bx < 3:
            value = 126 + grain // 2
            if (row == 1 and 35 < x < 100 and yy < 3) or (row == 3 and 110 < x < 160 and yy < 3):
                value += 17  # repaired mortar
        else:
            value = 157 + tones[row][col] + grain
            if yy < 7 or bx < 7:
                value += (7 - min(yy, bx)) * 2
            if yy > 59 or bx > 123:
                value -= (max(yy-59, bx-123)) * 3
            for sx, length, strength in streaks:
                distance = min((x-sx) % N, (sx-x) % N)
                if distance < 2 and yy < length:
                    value -= strength * (2-distance) * (length-yy) / length
        dirt = max(0, 1 - (N - 1 - y) / (12 + (x * 17 % 14)))
        px[x, y] = tuple(max(0, min(255, int(v))) for v in
                         (value - 22*dirt, value - 17*dirt, value - 28*dirt - 3))
d = ImageDraw.Draw(im)
for row in range(4):
    for _ in range(10):
        x = rng.randrange(N)
        y = row * 64 + rng.choice((4, 59))
        d.line((x, y, min(N-1, x+rng.randrange(2, 6)), y+1), fill=(124, 123, 116), width=2)
im.save(ROOT / 'pg_fence_cb.png', optimize=True)

# 0.4 m repeat: four individually weathered 0.2 m decorative blocks.
im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
for index, (top, left) in enumerate(( (0, 0), (0, 128), (128, 0), (128, 128) )):
    c = left + 64
    tone = (148, 159, 140, 153)[index]
    def shade(v):
        return (v, v, v-7, 255)
    d.rectangle((left, top, left+127, top+127), outline=shade(tone-25), width=5)
    d.rectangle((left+5, top+5, left+122, top+122), outline=shade(tone), width=9)
    d.polygon([(c, top+18), (left+110, top+64), (c, top+110), (left+18, top+64)], fill=shade(tone))
    d.polygon([(c, top+30), (left+98, top+64), (c, top+98), (left+30, top+64)], fill=(0, 0, 0, 0))
    d.rectangle((c-8, top+56, c+8, top+72), fill=shade(tone-3))
    for _ in range(95):
        x, y = rng.randrange(left, left+128), rng.randrange(top, top+128)
        if im.getpixel((x, y))[3]:
            delta = rng.randrange(-20, 13)
            d.point((x, y), fill=shade(max(0, tone+delta)))
    if index in (0, 2):
        d.line((left+9, top+10, left+20, top+10), fill=shade(tone-28), width=2)
        d.line((c+33, top+47, c+36, top+53), fill=shade(tone-32), width=2)
im.save(ROOT / 'pg_fence_openwork.png', optimize=True)

# 0.98 m repeat: seven 0.12 m boards separated by 0.02 m gaps.
im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
px = im.load()
board_tones = [-10, 5, -4, 11, -6, 7, 0]
for y in range(N):
    board, phase = divmod(y * 7, N)
    if phase < 256 * 6 / 7:
        for x in range(N):
            # Fine, slightly wandering horizontal wood grain, reversed on alternating boards.
            along = x if board % 2 == 0 else N-1-x
            grain = ((y * 37 + int(along / 28)) % 13 - 6) + rng.randrange(-2, 3)
            edge = 13 if phase < 12 else (-12 if phase > 205 else 0)
            v = board_tones[board] + grain + edge
            px[x, y] = tuple(max(0, min(255, c+v)) for c in (175, 135, 93)) + (255,)
im.save(ROOT / 'pg_fence_slat.png', optimize=True)

# Pale poured concrete, with subtle formwork lines and splashes near the base.
im = Image.new('RGB', (N, N))
px = im.load()
for y in range(N):
    for x in range(N):
        grain = rng.randrange(-4, 5)
        seam = -7 if y in (64, 65, 160, 161) else 0
        dirt = max(0, 1-(N-1-y)/(10+(x*13 % 18))) * (6+(x*7 % 6))
        px[x, y] = tuple(max(0, min(255, int(c+grain+seam-dirt))) for c in (216, 216, 211))
im.save(ROOT / 'pg_fence_retaining.png', optimize=True)

# 0.8 m tile at 512px: 50 x 200 mm spacing and 4.7 mm wires.
mesh_n = 512
im = Image.new('RGBA', (mesh_n, mesh_n), (35, 38, 40, 0))
d = ImageDraw.Draw(im)
for x in range(0, mesh_n + 1, 32):
    d.rectangle((x-1, 0, x+1, mesh_n-1), fill=(35, 38, 40, 255))
for y in range(0, mesh_n + 1, 128):
    d.rectangle((0, y-1, mesh_n-1, y+1), fill=(35, 38, 40, 255))
im.save(ROOT / 'pg_fence_mesh.png', optimize=True)
