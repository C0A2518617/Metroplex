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
im.save(ROOT / 'pg_fence_gate_legacy.png', optimize=True)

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

# Weathered stack-bond concrete; an independent stream leaves other fences unchanged.
import math
weather = random.Random(97201)
im = Image.new('RGB', (N, N))
pix = im.load()
# Subtle block-to-block variation over broad, continuous weathering.
block_tones = ((-3, 1), (2, -2), (-1, 3), (1, -3))
rain_columns = [(weather.randrange(N), weather.randrange(64),
                 weather.randrange(18, 58), weather.randrange(3, 13)) for _ in range(90)]
for y in range(N):
    row, yy = divmod(y, 64)
    for x in range(N):
        col, bx = divmod(x, 128)
        grain = weather.randrange(-12, 13)
        pore = -weather.randrange(14, 42) if weather.random() < .035 else 0
        chalk = 12 if weather.random() < .045 else 0
        rain = sum(strength * (1 - ((y-start) % N)/length)
                   for sx, start, length, strength in rain_columns
                   if min((x-sx) % N, (sx-x) % N) <= 1 and (y-start) % N < length)
        weathering = (5 * math.cos(2 * math.pi * y / N)
                      + 5 * math.sin(2 * math.pi * x / N + .7)
                      + 3 * math.sin(2 * math.pi * (x + y) / N))
        v = 130 + block_tones[row][col] + weathering + grain + pore + chalk - rain
        # Approximately 10 mm joints; horizontal mortar is slightly wider.
        if yy < 4 or bx < 3:
            v = 84 + grain * .55 + (9 if yy == 3 else 0)
        else:
            if yy < 8: v += (8-yy)*3
            if yy > 59: v -= (yy-59)*3
            if bx < 6: v += (6-bx)*2
            if bx > 124: v -= (bx-124)*2
        pix[x,y] = tuple(max(0,min(255,int(v+c))) for c in (2,-2,-8))
# Keep the weather stream above unchanged for the other generated textures.
# Build the final CB tile independently, at the same 0.8 m UV repeat.
cb_rng = random.Random(1300)
cb_n = 512
cb = Image.new('RGB', (cb_n, cb_n))
cb_px = cb.load()
tones = [[cb_rng.uniform(-3, 3) for _ in range(2)] for _ in range(4)]
# Each course has its own slightly displaced vertical joints. Horizontal
# joints vary by half-course, and wrap at both texture boundaries.
vertical = [[(col * 256 + cb_rng.randrange(-2, 3), cb_rng.uniform(5.2, 7.6))
             for col in range(2)] for row in range(4)]
horizontal = [[(row * 128 + cb_rng.randrange(-1, 2), cb_rng.uniform(6.0, 8.0))
               for col in range(2)] for row in range(4)]

def wrap_delta(value, center):
    return (value - center + cb_n / 2) % cb_n - cb_n / 2

for y in range(cb_n):
    row = y // 128
    for x in range(cb_n):
        col = x // 256
        vx, vw = min(vertical[row], key=lambda joint: abs(wrap_delta(x, joint[0])))
        hy, hw = min((horizontal[r][col] for r in range(4)),
                     key=lambda joint: abs(wrap_delta(y, joint[0])))
        dx, dy = wrap_delta(x, vx), wrap_delta(y, hy)
        noise = cb_rng.uniform(-5, 5)
        if abs(dx) < vw / 2 or abs(dy) < hw / 2:
            color = (60, 58, 54)
            noise *= .55
        else:
            color = (132, 128, 122)
            noise += tones[row][col]
            # Narrow raised mortar lips, with a shaded opposite edge.
            if 0 <= abs(dy) - hw / 2 < 1.5:
                noise += 9 if dy > 0 else -8
            if 0 <= abs(dx) - vw / 2 < 1.5:
                noise += 6 if dx > 0 else -6
        cb_px[x, y] = tuple(max(0, min(255, round(c + noise))) for c in color)

draw = ImageDraw.Draw(cb)
for row in range(4):
    for col in range(2):
        left, top = col * 256, row * 128
        # Keep small details within each block face so joint edges stay legible.
        for size, count in ((1, cb_rng.randrange(1100, 1500)),
                            (3, cb_rng.randrange(110, 170))):
            for _ in range(count):
                x = left + cb_rng.randrange(10, 246)
                y = top + cb_rng.randrange(10, 118)
                diameter = cb_rng.randrange(size, size + 2)
                delta = cb_rng.choice((-1, 1)) * cb_rng.randrange(7, 19)
                base = cb_px[x, y]
                color = tuple(max(0, min(255, c + delta)) for c in base)
                draw.ellipse((x, y, x + diameter - 1, y + diameter - 1), fill=color)
        for _ in range(cb_rng.randrange(3, 9)):
            x, y = left + cb_rng.randrange(12, 242), top + cb_rng.randrange(12, 114)
            w, h = cb_rng.randrange(2, 5), cb_rng.randrange(2, 4)
            draw.ellipse((x, y + 1, x + w, y + h + 1), fill=(151, 147, 140))
            draw.ellipse((x, y, x + w, y + h), fill=(86, 83, 78))
        for _ in range(cb_rng.randrange(0, 5)):
            x, y = left + cb_rng.randrange(12, 244), top + cb_rng.randrange(8, 112)
            length, width = cb_rng.randrange(15, 61), cb_rng.randrange(1, 4)
            strength = cb_rng.randrange(3, 9)
            # Modulo writes preserve continuity if a streak crosses a tile edge.
            for step in range(length):
                for offset in range(width):
                    sx, sy = (x + offset) % cb_n, (y + step) % cb_n
                    # Do not paint over mortar in a neighbouring course.
                    if min(cb_px[sx, sy]) > 75:
                        fade = strength * (1 - step / length)
                        cb_px[sx, sy] = tuple(round(max(0, c - fade)) for c in cb_px[sx, sy])

# A few small exposed chips and short cracks, kept away from tile boundaries.
for row, col, corner in ((0, 1, 0), (2, 0, 1), (3, 1, 0)):
    x = col * 256 + (8 if corner == 0 else 247)
    y = row * 128 + 8
    direction = 1 if corner == 0 else -1
    draw.polygon(((x, y), (x + direction * 7, y), (x, y + 5)), fill=(151, 147, 139))
for row, col in ((1, 0), (3, 1)):
    x, y = col * 256 + cb_rng.randrange(30, 220), row * 128 + cb_rng.randrange(25, 100)
    draw.line(((x, y), (x + 2, y + 2), (x + 1, y + 5)), fill=(79, 76, 71))

cb.save(ROOT / 'pg_fence_cb.png', optimize=True)
preview = Image.new('RGB', (cb_n * 3, cb_n * 3))
for y in range(3):
    for x in range(3):
        preview.paste(cb, (x * cb_n, y * cb_n))
preview_path = Path(__file__).resolve().parents[1] / 'out/ground/cb-preview.png'
preview_path.parent.mkdir(parents=True, exist_ok=True)
preview.save(preview_path, optimize=True)

# One .4 x .2 m block occupies the upper half of the square UV tile.
im = Image.new('RGBA', (N,N), (0,0,0,0))
d = ImageDraw.Draw(im)
# Concrete frame and interlaced arches, with actual transparent openings.
d.rectangle((0,0,255,127), fill=(130,126,120,255))
d.rectangle((0,0,255,127), outline=(84,80,74,255), width=3)
d.polygon([(18,17),(105,17),(70,55),(48,87),(18,100)], fill=(0,0,0,0))
d.polygon([(150,17),(237,17),(237,100),(207,87),(185,55)], fill=(0,0,0,0))
d.polygon([(92,57),(101,38),(128,20),(155,38),(164,57),(128,83)], fill=(0,0,0,0))
d.polygon([(25,111),(34,88),(48,75),(62,72),(76,80),(87,96),(91,111)], fill=(0,0,0,0))
d.polygon([(165,111),(169,96),(180,80),(194,72),(208,75),(222,88),(231,111)], fill=(0,0,0,0))
for _ in range(6000):
    x,y=weather.randrange(N),weather.randrange(128)
    if im.getpixel((x,y))[3]:
        v=weather.randrange(107,151)
        if x >= 3 and x < 253 and y >= 3 and y < 125:
            d.point((x,y), fill=(v+2,v-2,v-8,255))
im.save(ROOT / 'pg_fence_openwork.png', optimize=True)

# A single masked clump for two crossed thin boxes.
im = Image.new('RGBA', (N,N), (0,0,0,0))
d = ImageDraw.Draw(im)
for _ in range(42):
    root=weather.randrange(105,151)
    tip=weather.randrange(20,236)
    height=weather.randrange(35,215)
    color=weather.choice(((82,101,48,255),(104,119,60,255),(69,88,43,255),(125,130,74,255)))
    d.polygon([(root-5,255),(tip,height),(root+5,255)], fill=color)
# Keep filtering at the wrap seam from pulling leaf pixels across the tile.
d.rectangle((0, 0, N-1, 3), fill=(0,0,0,0))
d.rectangle((0, N-4, N-1, N-1), fill=(0,0,0,0))
im.save(ROOT / 'pg_fence_weeds.png', optimize=True)

# Broken edges and mottling keep the ground strip and moss from reading as ribbons.
im = Image.new('RGBA', (N,N), (0,0,0,0))
pix = im.load()
for x in range(N):
    edge = 19 + int(8*math.sin(x*.071)+5*math.sin(x*.19))
    for y in range(max(0,edge)):
        v=weather.randrange(-12,13)
        pix[x,y]=(max(0,50+v),max(0,46+v),max(0,35+v),255)
im.save(ROOT / 'pg_fence_soil.png', optimize=True)
im = Image.new('RGBA', (N,N), (0,0,0,0))
pix = im.load()
for x in range(N):
    height = max(0,int(11+8*math.sin(x*.09)+6*math.sin(x*.23)))
    for y in range(22-height,22):
        if weather.random() < .70:
            v=weather.randrange(-14,15)
            pix[x,y]=(75+v,88+v,52+v,255)
im.save(ROOT / 'pg_fence_moss.png', optimize=True)
