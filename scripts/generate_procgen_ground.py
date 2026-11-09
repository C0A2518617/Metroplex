#!/usr/bin/env python3
"""Generate deterministic, periodic residential ground albedos with Pillow."""
from pathlib import Path
import random
import math
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1] / 'assets_source/textures/buildings'
N = 256


def field(rng, cells):
    values = [[rng.random() for _ in range(cells)] for _ in range(cells)]
    result = []
    for y in range(N):
        fy = y * cells / N
        iy = int(fy)
        v = fy - iy
        v = v*v*(3-2*v)
        row = []
        for x in range(N):
            fx = x * cells / N
            ix = int(fx)
            u = fx - ix
            u = u*u*(3-2*u)
            a = values[iy % cells][ix % cells] * (1-u) + values[iy % cells][(ix+1) % cells] * u
            b = values[(iy+1) % cells][ix % cells] * (1-u) + values[(iy+1) % cells][(ix+1) % cells] * u
            row.append(a*(1-v)+b*v)
        result.append(row)
    return result


def blend(a, b, t):
    return tuple(a[i]*(1-t)+b[i]*t for i in range(3))


def generate(name, kind, seed):
    rng = random.Random(seed)
    broad, medium, fine = (field(rng, n) for n in (3, 9, 32))
    im = Image.new('RGB', (N, N))
    p = im.load()
    for y in range(N):
        for x in range(N):
            b, m, f = broad[y][x], medium[y][x], fine[y][x]
            grass = blend((93, 132, 49), (129, 160, 73), b*.65+m*.35)
            soil = blend((143, 126, 99), (181, 167, 142), b*.55+m*.45)
            gravel = blend((144, 141, 126), (192, 186, 167), m*.65+f*.35)
            if kind == 'lawn': c = grass
            elif kind == 'patchy':
                c = blend(grass, soil, max(0, min(1, (b*.6+m*.4-.48)*4)))
                c = blend(c, (170, 164, 93), max(0, (m-.66)*1.5))
            elif kind == 'yard': c = blend(soil, gravel, .48 + (f-.5)*.35)
            elif kind == 'soil': c = soil
            elif kind == 'weeds': c = blend(gravel, grass, max(0, min(.75, (b*.45+m*.55-.51)*3)))
            else:
                c = blend((155, 157, 151), (196, 196, 185), b*.6+m*.4)
                moss = max(0, (m*.6+b*.4-(.52 if kind == 'aged' else .68))*2)
                c = blend(c, (112, 135, 91), min(.55, moss))
            if kind in ('soil', 'patchy'):
                # Winding, intermittent compacted foot traffic, periodic at the edges.
                path = abs(math.sin(2*math.pi*(x/N + .08*math.sin(2*math.pi*y/N))))
                wear = max(0, 1-path*12) * max(0, (m-.36)*1.3)
                c = blend(c, (137, 122, 98), min(.35, wear))
            grain = rng.randrange(-13, 14) + (f-.5)*13
            p[x, y] = tuple(max(0, min(255, int(v+grain))) for v in c)
    d = ImageDraw.Draw(im)
    # Wrap small marks around edges so no artificial seam is introduced.
    for _ in range(900 if kind in ('lawn', 'patchy') else 450):
        x, y = rng.randrange(N), rng.randrange(N)
        col = (72, 112, 43) if kind in ('lawn', 'patchy', 'weeds') else (125, 121, 107)
        lean = rng.randrange(-2, 3)
        for dx in (-N, 0, N):
            for dy in (-N, 0, N):
                d.line((x+dx, y+dy, x+dx+lean, y+dy+2), fill=col)
    if kind in ('concrete', 'aged'):
        # One irregular, wrapping crack; no regular grid of pavement blocks.
        points = [(0, 115), (35, 119), (67, 112), (103, 121), (142, 116), (182, 124), (220, 111), (256, 115)]
        d.line(points, fill=(117, 119, 110), width=1)
        # A fine expansion joint and sparse tufts break up the worn slab.
        d.line((0, 51, 255, 51), fill=(148, 151, 142), width=1)
        for _ in range(15 if kind == 'aged' else 5):
            x = rng.randrange(N)
            y = rng.choice((50, 115)) + rng.randrange(-2, 3)
            for dx in (-N, 0, N):
                d.line((x+dx, y, x+dx-2, y-4), fill=(99, 126, 77))
                d.line((x+dx, y, x+dx+2, y-3), fill=(116, 139, 89))
    im.save(ROOT / (name + '.png'), optimize=True)


if __name__ == '__main__':
    for i, (name, kind) in enumerate((('pg_ground_lawn_bright', 'lawn'),
        ('pg_ground_lawn_patchy', 'patchy'), ('pg_ground_yard_gravel_soil', 'yard'),
        ('pg_ground_soil_packed_dry', 'soil'), ('pg_ground_concrete_weathered', 'concrete'),
        ('pg_ground_gravel_mixed_weeds', 'weeds'), ('pg_ground_concrete_aged', 'aged'))):
        generate(name, kind, 21452+i)
