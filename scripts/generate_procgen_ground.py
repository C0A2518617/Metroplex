#!/usr/bin/env python3
"""Generate deterministic, periodic residential ground albedos with Pillow."""
from pathlib import Path
import random
import math
import struct
import sys
import zlib

try:
    from PIL import Image, ImageDraw
except ImportError:
    Image = ImageDraw = None

ROOT = Path(__file__).resolve().parents[1] / 'assets_source/textures/buildings'
N = 256


def field(rng, cells, size=N):
    values = [[rng.random() for _ in range(cells)] for _ in range(cells)]
    result = []
    for y in range(size):
        fy = y * cells / size
        iy = int(fy)
        v = fy - iy
        v = v*v*(3-2*v)
        row = []
        for x in range(size):
            fx = x * cells / size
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



def generate_retaining_stone(seed):
    """Build a periodic wall from weighted, warped Voronoi stones."""
    size = 512
    rng = random.Random(seed)
    broad, medium, fine, grain, warp_x, warp_y = (
        field(rng, n, size) for n in (5, 25, 90, 180, 8, 8))

    # Rejection sampling on a torus prevents clusters while retaining different
    # cell sizes. Power weights further vary each stone's footprint.
    seeds = []
    while len(seeds) < 22:
        x, y = rng.uniform(0, size), rng.uniform(0, size)
        if all(math.hypot((x-sx+size/2) % size-size/2,
                          (y-sy+size/2) % size-size/2) >= 55
               for sx, sy, _, _, _ in seeds):
            seeds.append((x, y, rng.uniform(-1800, 1800),
                          rng.uniform(-14, 14), rng.uniform(-3, 3)))

    streaks = [(rng.randrange(size), rng.uniform(.7, 2.0), rng.uniform(4, 12),
                rng.uniform(0, 2*math.pi)) for _ in range(9)]
    lime = [(rng.randrange(size), rng.uniform(.7, 1.5), rng.uniform(0, 2*math.pi))
            for _ in range(3)]
    im = Image.new('RGB', (size, size))
    px = im.load()
    joints = []
    # Store boundary distance and closest competing seed for lighting and details.
    for y in range(size):
        for x in range(size):
            wx = x + (warp_x[y][x]-.5)*12
            wy = y + (warp_y[y][x]-.5)*12
            nearest = []
            for index, (sx, sy, weight, _, _) in enumerate(seeds):
                dx = (wx-sx+size/2) % size-size/2
                dy = (wy-sy+size/2) % size-size/2
                # The (1, 1) axis is the long axis at 45 degrees.
                # The closest periodic image can differ from the closest in
                # each coordinate when the distance metric is rotated.
                images = ((dx, dy), (dx-math.copysign(size, dx), dy),
                          (dx, dy-math.copysign(size, dy)))
                distance2, dx, dy = min(
                    (((ix+iy)**2 / 1.4**2 + (iy-ix)**2)*.5, ix, iy)
                    for ix, iy in images)
                nearest.append((distance2-weight, index, dx, dy))
            nearest.sort(key=lambda item: item[0])
            first, second = nearest[:2]
            _, index, dx, dy = first
            _, _, dx2, dy2 = second
            # Difference of power distances divided by its gradient estimates
            # distance to the boundary in pixels, including weighted cells.
            ax, ay = dx2-dx, dy2-dy
            gx = ax*(1+1/1.4**2) + ay*(1/1.4**2-1)
            gy = ay*(1+1/1.4**2) + ax*(1/1.4**2-1)
            distance = max(0, (second[0]-first[0]) / max(1, math.hypot(gx, gy)))
            b, m, f, g = broad[y][x], medium[y][x], fine[y][x], grain[y][x]
            joint = 1.5 + 4.5*m  # full width varies approximately 3?12 pixels
            rain = sum(strength * math.exp(-(((x-sx+256) % size-256)/width)**2) *
                       (.55 + .45*math.sin(2*math.pi*y/size+phase))
                       for sx, width, strength, phase in streaks
                       if abs((x-sx+256) % size-256) < width*3)
            efflorescence = sum(9*math.exp(-(((x-sx+256) % size-256)/width)**2) *
                                max(0, math.sin(2*math.pi*y/size+phase))
                                for sx, width, phase in lime
                                if abs((x-sx+256) % size-256) < width*3)
            if distance < joint:
                shade = (m-.5)*18 + (f-.5)*14
                c = (52+shade, 50+shade, 46+shade)
                if distance < 1.2 and x % 3 == 0 and y % 3 == 0:
                    joints.append((x, y))
            else:
                _, _, _, tone, warmth = seeds[index]
                # Boundary distance rounds each face, while the boundary normal
                # gives the upper-left edge a highlight and the opposite edge shade.
                rounding = -35 + 49*min(1, max(0, (distance-joint)/45))
                normal_length = max(1, math.hypot(gx, gy))
                directional = -(gx+gy)/normal_length * 12 * max(0, 1-(distance-joint)/22)
                relief = (tone + rounding + directional + (b-.5)*22 +
                          (m-.5)*17 + (f-.5)*17 + (g-.5)*12 - rain + efflorescence)
                c = (139+warmth+relief, 134+relief, 125-warmth+relief)
            moss = max(0, (b*.55+m*.45-.53)*2.5) * max(0, 1-distance/12) * .55
            c = blend(c, (75, 91, 61), moss)
            px[x, y] = tuple(max(0, min(255, int(v))) for v in c)

    # Short dark cavities follow existing joints, including across tile edges.
    rng.shuffle(joints)
    for cx, cy in joints[:8]:
        radius = rng.uniform(5, 15)
        for oy in range(-16, 17):
            for ox in range(-16, 17):
                if ox*ox+oy*oy > radius*radius:
                    continue
                x, y = (cx+ox) % size, (cy+oy) % size
                r, g, b = px[x, y]
                if r < 67 and g < 67 and b < 67:
                    px[x, y] = (max(0, r-28), max(0, g-27), max(0, b-25))

    # Tufts use random joint positions, not preferentially vertices.
    draw = ImageDraw.Draw(im)
    for x, y in joints[8:28]:
        for dx in (-size, 0, size):
            for dy in (-size, 0, size):
                for color, lean, height in (((48, 67, 39), -4, 7),
                                             ((76, 104, 51), 1, 10),
                                             ((113, 130, 69), 4, 6)):
                    draw.line((x+dx, y+dy+2, x+dx+lean, y+dy-height), fill=color, width=1)
    im.save(ROOT / 'retaining_stone_masonry.png', optimize=True)


def generate_retaining(name, kind, seed):
    """Generate a seamless 512px retaining wall with a fixed random seed."""
    if kind == 'stone':
        generate_retaining_stone(seed)
        return
    size = 512
    rng = random.Random(seed)
    broad, medium, fine = (field(rng, n, size) for n in (5, 23, 90))
    im = Image.new('RGB', (size, size))
    px = im.load()
    palette = ((139, 139, 132), (151, 145, 132), (128, 138, 142),
               (157, 150, 140), (151, 132, 126), (137, 134, 124))
    tones = [[rng.choice(palette) for _ in range(6)] for _ in range(6)]
    # Vertex offsets are shared by adjacent stones; opposite tile edges wrap.
    offsets = [[rng.uniform(-3, 3) for _ in range(6)] for _ in range(6)]
    streaks = [(rng.randrange(size), rng.uniform(1.0, 3.5), rng.uniform(5, 17),
                rng.uniform(0, 2*math.pi)) for _ in range(30)]
    for y in range(size):
        rowpos = y * 6 / size
        row = int(rowpos)
        ry = rowpos - row
        for x in range(size):
            b, m, f = broad[y][x], medium[y][x], fine[y][x]
            grain = rng.uniform(-9, 9)
            rain = 0.0
            for sx, width, strength, phase in streaks:
                distance = abs((x - sx + size/2) % size - size/2)
                if distance < width * 3:
                    rain += strength * math.exp(-distance*distance/(width*width)) * (
                        .55 + .45*math.sin(2*math.pi*y/size + phase))
            if kind == 'stone':
                # Straight, slightly tilted vertical edges, staggered half a stone.
                xp = (x * 6 / size + .5 * (row % 2)) % 6
                col = int(xp)
                left = col * size / 6 + (offsets[row][col] * (1-ry) +
                        offsets[(row+1) % 6][col] * ry)
                rightcol = (col+1) % 6
                right = (col+1) * size / 6 + (offsets[row][rightcol] * (1-ry) +
                         offsets[(row+1) % 6][rightcol] * ry)
                localx = xp * size / 6
                dx = min(localx-left, right-localx)
                dy = min(ry, 1-ry) * size / 6
                edge = min(dx, dy)
                if edge < 2.5:
                    c = (53, 55, 51)
                    relief = (m-.5)*13 + grain*.35
                else:
                    c = tones[row][col]
                    # A dark bevel and narrow top-lit rim give each block depth.
                    relief = -25*max(0, 1-(edge-2.5)/9)
                    relief += 13*max(0, 1-abs(ry*size/6-5)/4)
                    relief += (b-.5)*17 + (m-.5)*35 + (f-.5)*30 + grain
                # Moss concentrates in lower courses and near mortar, fading at the repeat.
                lower = max(0, 1-abs(y-size*.88)/(size*.16))
                moss = max(0, (b*.55+m*.45-.43)*2.5) * lower
                moss *= .4 + .6*max(0, 1-max(edge, 0)/16)
                c = blend(c, (78, 101, 70), min(.6, moss))
                relief += rain*.25
            else:
                # Two 90cm panels across; each has a 2x2 grid of tie holes.
                panel_x = x % 256
                panel_edge = min(panel_x, 256-panel_x)
                joint_y = min(abs(y-256), y, size-y)
                relief = (b-.5)*15 + (m-.5)*12 + (f-.5)*9 + grain*.5
                relief += 2.5*math.sin(2*math.pi*y/19)
                if y % 32 < 1: relief -= 5
                if panel_edge < 2: relief -= 23
                if joint_y < 2: relief -= 25
                for hx in (64, 192, 320, 448):
                    for hy in (128, 384):
                        d = math.hypot(x-hx, y-hy)
                        if d < 5: relief -= 45 * (1-d/8)
                        elif d < 7: relief += 5
                relief -= rain
                # Dirt at the foot also wraps smoothly into the next vertical repeat.
                foot = max(0, 1-min(y, size-y)/35)
                relief -= foot * (8 + 18*m)
                c = blend((160, 158, 152), (103, 116, 91),
                          min(.35, foot*max(0, (b+m-0.85))*.5))
                if rng.random() < .003: relief -= rng.uniform(15, 35)
            px[x, y] = tuple(max(0, min(255, int(v+relief))) for v in c)
    im.save(ROOT / (name + '.png'), optimize=True)


def retaining_preview():
    """Show a three-by-three repeat of the stone wall."""
    preview = Image.new('RGB', (1536, 1536))
    with Image.open(ROOT / 'retaining_stone_masonry.png') as tile:
        for y in range(3):
            for x in range(3):
                preview.paste(tile, (x*512, y*512))
    destination = ROOT.parents[2] / 'out/ground/retaining-preview.png'
    destination.parent.mkdir(parents=True, exist_ok=True)
    preview.save(destination)


def generate_life_textures():
    """Generate deterministic life textures without extra dependencies."""
    def save(name, pixels, channels):
        def chunk(kind, data):
            return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
        raw = b''.join(b'\0' + bytes(pixels[y*N*channels:(y+1)*N*channels]) for y in range(N))
        header = struct.pack('>IIBBBBB', N, N, 8, 6 if channels == 4 else 2, 0, 0, 0)
        (ROOT / (name+'.png')).write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) +
                                           chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
    for name, seed, sparse in (('foliage_shrub', 1330, False), ('foliage_tree', 1331, True)):
        rng = random.Random(seed)
        pixels = bytearray(N*N*4)
        clusters = [(65,145,53,72), (130,105,70,90), (190,145,52,72), (130,185,82,48)]
        for _ in range(480 if not sparse else 310):
            cx, cy, rx, ry = rng.choice(clusters)
            x, y = rng.gauss(cx,rx*.48), rng.gauss(cy,ry*.48)
            if not (8 < x < 248 and 8 < y < 248): continue
            shade = rng.uniform(0,1)*.7 + .3*(1-y/N)
            col = tuple(int(c) for c in blend((36,70,30),(110,150,60),shade)) + (255,)
            w, h = rng.randrange(5,14), rng.randrange(4,10)
            for py in range(max(0,int(y-h)), min(N,int(y+h)+1)):
                for px in range(max(0,int(x-w)), min(N,int(x+w)+1)):
                    if ((px-x)/w)**2 + ((py-y)/h)**2 <= 1:
                        at = (py*N+px)*4
                        pixels[at:at+4] = bytes(col)
        save(name,pixels,4)
    # Periodic, overlapping opaque leaves over a low-frequency shadow field.
    rng = random.Random(1334)
    shade = field(rng, 5)
    hedge = bytearray(N*N*3)
    for y in range(N):
        for x in range(N):
            v = shade[y][x] - .5
            at = (y*N+x)*3
            hedge[at:at+3] = bytes(int(c + v*12) for c in (28, 50, 22))
    for _ in range(3400):
        x, y = rng.randrange(N), rng.randrange(N)
        rx, ry = rng.randrange(4, 11), rng.randrange(2, 6)
        angle = rng.uniform(0, math.pi)
        ca, sa = math.cos(angle), math.sin(angle)
        light = rng.uniform(-19, 20) + (shade[y][x]-.5)*18
        # Occasional young shoots add yellow-green flecks to the mature leaves.
        young = rng.random() < .17
        base = (105, 145, 55) if young else (57, 102, 43)
        color = tuple(max(0, min(255, int(c + light*f))) for c, f in
                      zip(base, (.65, 1., .55)))
        for dy in range(-11, 12):
            for dx in range(-11, 12):
                u, v = dx*ca+dy*sa, -dx*sa+dy*ca
                radius = (u/rx)**2 + (v/ry)**2
                if radius <= 1:
                    at = (((y+dy) % N)*N+(x+dx) % N)*3
                    edge = .72 if radius > .78 else 1.
                    hedge[at:at+3] = bytes(int(c*edge) for c in color)
    save('foliage_hedge', hedge, 3)
    dry = bytearray(len(hedge))
    for at in range(0, len(hedge), 3):
        r, g, b = hedge[at:at+3]
        dry[at:at+3] = bytes((min(255, int(r*1.12)), int(g*.90), int(b*.80)))
    save('foliage_hedge_dry', dry, 3)
    # A rounded spray of the same small leaves, with transparent gaps and edges.
    rng = random.Random(1336)
    leaf = bytearray(N*N*4)
    for _ in range(650):
        x, y = rng.randrange(N), rng.randrange(N)
        if ((x-128)/112)**2 + ((y-135)/105)**2 > rng.uniform(.55, 1.0):
            continue
        rx, ry = rng.randrange(5, 12), rng.randrange(3, 7)
        angle = rng.uniform(0, math.pi)
        ca, sa = math.cos(angle), math.sin(angle)
        light = rng.uniform(-19, 20)
        base = (105, 145, 55) if rng.random() < .17 else (57, 102, 43)
        color = tuple(max(0, min(255, int(c + light*f))) for c, f in zip(base, (.65, 1., .55)))
        for dy in range(-12, 13):
            for dx in range(-12, 13):
                px, py = x+dx, y+dy
                if not (0 <= px < N and 0 <= py < N):
                    continue
                u, v = dx*ca+dy*sa, -dx*sa+dy*ca
                radius = (u/rx)**2 + (v/ry)**2
                if radius <= 1:
                    edge = .72 if radius > .78 else 1.
                    at = (py*N+px)*4
                    leaf[at:at+4] = bytes(tuple(int(c*edge) for c in color)+(255,))
    save('foliage_hedge_leaf', leaf, 4)
    for name, seed in (('trunk_bark',1332), ('pot_terracotta',1333)):
        rng = random.Random(seed)
        stripes = [rng.uniform(-17,17) for _ in range(N)]
        pixels = bytearray()
        for y in range(N):
            for x in range(N):
                grain = rng.uniform(-8,8)
                if name == 'trunk_bark':
                    v, base = stripes[x]+grain+4*math.sin(y/18+x/7), (102,84,65)
                else:
                    v, base = grain+(7 if y%54 < 2 else 0), (175,94,59)
                pixels.extend(max(0,min(255,int(c+v))) for c in base)
        save(name,pixels,3)


if __name__ == '__main__':
    if sys.argv[1:] == ['--life-only']:
        generate_life_textures()
        sys.exit(0)
    if Image is None:
        raise SystemExit('Pillow is required for ground and retaining textures')
    for i, (name, kind) in enumerate((('pg_ground_lawn_bright', 'lawn'),
        ('pg_ground_lawn_patchy', 'patchy'), ('pg_ground_yard_gravel_soil', 'yard'),
        ('pg_ground_soil_packed_dry', 'soil'), ('pg_ground_concrete_weathered', 'concrete'),
        ('pg_ground_gravel_mixed_weeds', 'weeds'), ('pg_ground_concrete_aged', 'aged'))):
        generate(name, kind, 21452+i)

    generate_retaining('retaining_stone_masonry', 'stone', 13521)
    generate_retaining('retaining_concrete_formed', 'concrete', 13522)
    retaining_preview()
    generate_life_textures()
