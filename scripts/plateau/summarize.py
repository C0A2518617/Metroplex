#!/usr/bin/env python3
"""Summarise tile_report.py output: python3 scripts/plateau/summarize.py out/plateau/stats > out/plateau/summary.md"""
import colorsys, glob, json, math, random, statistics, sys

def pct(v, qs=(5, 25, 50, 75, 95)):
    v = sorted(v)
    return [round(v[min(len(v) - 1, int(len(v) * q / 100))], 1) for q in qs]

def load(pattern):
    out = []
    for f in sorted(glob.glob(pattern)):
        out += [json.loads(l) for l in open(f, encoding='utf-8')]
    return out

d = sys.argv[1]
b = load(d + '/*.bldg.jsonl'); t = load(d + '/*.tex.jsonl')
print('# PLATEAU Tokyo 23-ku 2022 summary (tiles: %d, buildings: %d, textures: %d)\n' % (len(glob.glob(d + '/*.bldg.jsonl')), len(b), len(t)))
hs = [x['h'] for x in b if x.get('h')]
print('## Height (m) p5/25/50/75/95:', pct(hs))
bins = [(0, 6), (6, 10), (10, 15), (15, 25), (25, 45), (45, 100), (100, 1000)]
print('\n| height band | share |\n|---|---|')
for lo, hi in bins:
    print('| %d-%d m | %.1f%% |' % (lo, hi, 100 * sum(lo <= h < hi for h in hs) / len(hs)))
ar = [x['area'] for x in b if x.get('area')]
print('\n## Footprint area (m2) p5/25/50/75/95:', pct(ar))
asp = [x['w'] / x['d'] for x in b if x.get('w') and x.get('d') and x['d'] > 1]
print('## Footprint long/short ratio p5/25/50/75/95:', pct(asp))
print('## Width x depth median:', statistics.median(x['w'] for x in b if x.get('w')), 'x', statistics.median(x['d'] for x in b if x.get('d')))
print('\n## Height vs footprint (median footprint by height band)\n\n| band | median area | median long side | median short side |\n|---|---|---|---|')
for lo, hi in bins:
    s = [x for x in b if x.get('h') and lo <= x['h'] < hi and x.get('area')]
    if len(s) > 5:
        print('| %d-%d m | %.0f | %.1f | %.1f |' % (lo, hi, statistics.median(x['area'] for x in s), statistics.median(x['w'] for x in s), statistics.median(x['d'] for x in s)))
fl = [x['flat'] for x in b if 'flat' in x]
if fl:
    print('\n## Roof: flat-roof share (LOD2 buildings: %d)' % len(fl))
    print('- buildings with >=90%% flat roof: %.1f%%' % (100 * sum(f >= .9 for f in fl) / len(fl)))
    for lo, hi in bins[:6]:
        s = [x['flat'] for x in b if 'flat' in x and x.get('h') and lo <= x['h'] < hi]
        if len(s) > 5: print('- %d-%d m: flat>=0.9 %.0f%% (n=%d)' % (lo, hi, 100 * sum(f >= .9 for f in s) / len(s), len(s)))

def hsv(c): return colorsys.rgb_to_hsv(*(v / 255 for v in c))
for kind in ('WallSurface', 'RoofSurface'):
    s = [x for x in t if x['kind'] == kind and min(x['size']) >= 8]
    if not s: continue
    cols = [x['mean'] for x in s]
    sat = [hsv(c)[1] for c in cols]; val = [hsv(c)[2] for c in cols]
    print('\n## %s textures (n=%d) mean colour' % (kind, len(s)))
    print('- saturation p5/25/50/75/95:', pct(sat), ' value:', pct(val))
    print('- share saturation<0.15 (neutral): %.0f%%, 0.15-0.30: %.0f%%, >0.30: %.0f%%' % (
        100 * sum(v < .15 for v in sat) / len(sat), 100 * sum(.15 <= v < .30 for v in sat) / len(sat), 100 * sum(v >= .30 for v in sat) / len(sat)))
    # k-means palette
    rnd = random.Random(2); k = 10; cent = rnd.sample(cols, k)
    for _ in range(25):
        grp = [[] for _ in range(k)]
        for c in cols:
            grp[min(range(k), key=lambda i: sum((c[j] - cent[i][j]) ** 2 for j in range(3)))].append(c)
        cent = [tuple(sum(c[j] for c in g) / len(g) for j in range(3)) if g else cent[i] for i, g in enumerate(grp)]
    order = sorted(range(k), key=lambda i: -len(grp[i]))
    print('- palette (share, #hex):')
    for i in order: print('  - %.0f%% #%02x%02x%02x' % (100 * len(grp[i]) / len(cols), *[round(v) for v in cent[i]]))
