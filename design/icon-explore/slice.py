import sys, os
from PIL import Image, ImageDraw
src, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)

def clean(im, cut=170):
    r, g, b, a = im.split()
    a = a.point(lambda p: 0 if p < cut else 255)
    return Image.merge('RGBA', (r, g, b, a))

def runs(proj, min_len=40, merge=12):
    rs, start = [], None
    for i, v in enumerate(proj + [0]):
        if v and start is None: start = i
        if not v and start is not None: rs.append([start, i]); start = None
    merged = []
    for r in rs:
        if merged and r[0] - merged[-1][1] < merge: merged[-1][1] = r[1]
        else: merged.append(r)
    return [r for r in merged if r[1] - r[0] >= min_len]

def save_icon(im, path, size=256, pad=0.04, side=None):
    # side: shared canvas size so tiles keep one scale across a sheet (tall buildings
    # then rise from a same-sized block instead of shrinking it); bottom-aligned.
    bb = im.getchannel('A').getbbox(); c = im.crop(bb)
    s = int((side or max(c.size)) * (1 + pad * 2))
    y = (s - c.height) // 2 if side is None else s - c.height - int(s * pad / (1 + pad * 2))
    sq = Image.new('RGBA', (s, s)); sq.paste(c, ((s - c.width) // 2, y))
    sq.resize((size, size), Image.LANCZOS).save(path)

import json
jobs = json.load(open(sys.argv[3])) if len(sys.argv) > 3 else [
    ('construction-diorama-1b.png', [['road', 'emergency', 'terrain']], 'large'),
    ('construction-diorama-2.png', [['zoning', 'supply', 'landValue', 'area-old', 'demolish']], 'large'),
    ('area-large-b.png', [['area']], 'large'),
    ('construction-small.png', [['roads', 'zoning', 'supply', 'emergency'], ['landValue', 'terrain', 'area', 'demolish']], 'small'),
    ('zoning-small-b.png', [['zoning']], 'small'),
]
for f, grid, kind, *flags in jobs:
    uniform = 'uniform' in flags
    pending = []
    im = clean(Image.open(os.path.join(src, f)).convert('RGBA'))
    a = im.getchannel('A'); w, h = im.size
    px = a.load()
    rowp = [1 if any(px[x, y] for x in range(0, w, 2)) else 0 for y in range(h)]
    rows = runs(rowp)
    if len(rows) < len(grid):
        # Rows overlap vertically: cut at the least-inked row near each even split.
        counts = [sum(1 for x in range(0, w, 2) if px[x, y]) for y in range(h)]
        a, b = rows[0][0], rows[-1][1]; k = len(grid); cuts = [a]
        for i in range(1, k):
            c = a + (b - a) * i // k; r = (b - a) // (6 * k)
            cuts.append(min(range(c - r, c + r), key=lambda y: counts[y]))
        rows = [[cuts[i], cuts[i + 1] if i + 1 < k else b] for i in range(k)]
    assert len(rows) == len(grid), (f, rows)
    for (y0, y1), names in zip(rows, grid):
        colp = [1 if any(px[x, y] for y in range(y0, y1, 2)) else 0 for x in range(w)]
        cols = runs(colp)
        if len(cols) < len(names):
            # Touching tiles: split oversized runs at the column with the least ink near each expected boundary.
            counts = [sum(1 for y in range(y0, y1, 2) if px[x, y]) for x in range(w)]
            unit = sum(b - a for a, b in cols) / len(names)
            split = []
            for a, b in cols:
                k = max(1, round((b - a) / unit))
                cuts = [a]
                for i in range(1, k):
                    c = a + (b - a) * i // k; r = (b - a) // (4 * k)
                    cuts.append(min(range(c - r, c + r), key=lambda x: counts[x]))
                cuts.append(b)
                split += [[cuts[i], cuts[i + 1]] for i in range(k)]
            cols = split
        assert len(cols) == len(names), (f, cols)
        for (x0, x1), n in zip(cols, names):
            n = {'road': 'roads'}.get(n, n)
            pending.append((im.crop((x0, y0, x1, y1)), os.path.join(out, f'{n}-{kind}.png')))
    # Uniform sheets share the block width; only art taller than that canvas shrinks.
    side = max(c.crop(c.getchannel('A').getbbox()).width for c, _ in pending) if uniform else None
    for crop, path in pending:
        save_icon(crop, path, side=side and max(side, *crop.crop(crop.getchannel('A').getbbox()).size))
print(sorted(os.listdir(out)))
