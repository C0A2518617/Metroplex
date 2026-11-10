#!/usr/bin/env python3
"""Compare game building JSONL with tile_report.py output; writes Markdown to stdout."""
import argparse
import colorsys
import json
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TEXTURES = ROOT / 'assets_source/textures/buildings'
BANDS = [(0, 6), (6, 10), (10, 15), (15, 25), (25, 45), (45, 100), (100, 1000), (1000, math.inf)]


def read_jsonl(path):
    with path.open(encoding='utf-8-sig') as f:
        for line_no, line in enumerate(f, 1):
            if line.strip():
                try:
                    yield json.loads(line)
                except json.JSONDecodeError as e:
                    raise ValueError(f'{path}:{line_no}: {e}') from e


def number(value):
    return value if isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value) and value > 0 else None


def texture_means(ids):
    try:
        from PIL import Image
    except ImportError as e:
        raise SystemExit('Pillow is required: python3 -m pip install Pillow') from e
    result = {}
    for line in (TEXTURES / 'textures.manifest').read_text(encoding='utf-8-sig').splitlines():
        fields = line.split('|')
        if len(fields) < 4 or fields[0] != 'texture':
            continue
        if int(fields[1]) not in ids and fields[2] not in ids:
            continue
        path = TEXTURES / fields[3]
        if path.suffix.lower() not in ('.png', '.jpg', '.jpeg', '.webp') or not path.is_file():
            continue
        with Image.open(path) as im:
            rgba = im.convert('RGBA')
            # Histogram avoids allocating a Python tuple for every pixel.
            mask = rgba.getchannel('A').point(lambda a: 255 if a > 200 else 0)
            count = mask.histogram()[255]
            if count:
                rgb = []
                for channel in rgba.split()[:3]:
                    hist = channel.histogram(mask)
                    rgb.append(sum(i * n for i, n in enumerate(hist)) / count)
                result[int(fields[1])] = rgb
                result[fields[2]] = rgb
    return result


def percent(n, total):
    return f'{100*n/total:.1f}% (n={total})' if total else 'N/A (n=0)'


def quantiles(values):
    if not values:
        return 'N/A (n=0)'
    values = sorted(values)
    return ', '.join(f'{values[min(len(values)-1, int(len(values)*q/100))]:.2f}' for q in (5, 25, 50, 75, 95)) + f' (n={len(values)})'


def positive(records, getter):
    return [v for x in records if (v := number(getter(x))) is not None]


def dims(records, game):
    result = []
    for x in records:
        fp = x.get('footprint') or {} if game else x
        w = number(fp.get('width_m') if game else fp.get('w'))
        d = number(fp.get('depth_m') if game else fp.get('d'))
        if w and d:
            result.append((max(w, d), min(w, d)))
    return result


def game_colours(records, means):
    colours = []
    for x in records:
        facade = x.get('facade') or {}
        colour = facade.get('mean_rgb')
        if not (isinstance(colour, list) and len(colour) >= 3 and all(isinstance(v, (int, float)) and math.isfinite(v) and 0 <= v <= 255 for v in colour[:3])):
            colour = means.get(facade.get('texture_id', facade.get('texture')))
        if colour is None and facade.get('texture') == '':
            colour = [255, 255, 255]
        if colour is None:
            continue
        tint = facade.get('tint')
        if isinstance(tint, list) and len(tint) >= 3 and all(isinstance(v, (int, float)) and math.isfinite(v) and 0 <= v <= 1 for v in tint[:3]):
            colour = [colour[i] * tint[i] for i in range(3)]
        colours.append(colour)
    return colours


def saturation(colour):
    return colorsys.rgb_to_hsv(*(v / 255 for v in colour[:3]))[1]


def main():
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path, help='game building JSONL')
    parser.add_argument('plateau', type=Path, help='directory containing *.bldg.jsonl and *.tex.jsonl')
    args = parser.parse_args()
    files = sorted(args.plateau.glob('*.bldg.jsonl'))
    if not files:
        parser.error('no *.bldg.jsonl files found')
    game = list(read_jsonl(args.game))
    plateau = [x for p in files for x in read_jsonl(p)]
    textures = [x for p in sorted(args.plateau.glob('*.tex.jsonl')) for x in read_jsonl(p)]
    gh = positive(game, lambda x: x.get('height_incl_attachments_m', x.get('height_m')))
    ph = positive(plateau, lambda x: x.get('h'))
    print(f'# Building comparison\n\nGame: {len(game)} records; PLATEAU: {len(plateau)} buildings in {len(files)} tiles. Missing values are excluded per metric.')
    print('\n## Height bands\n\n| metres | Game | PLATEAU |\n|---|---:|---:|')
    for lo, hi in BANDS:
        label = f'{lo}–{hi}' if math.isfinite(hi) else f'{lo}+'
        print(f'| {label} | {percent(sum(lo <= h < hi for h in gh), len(gh))} | {percent(sum(lo <= h < hi for h in ph), len(ph))} |')
    gd, pd = dims(game, True), dims(plateau, False)
    ga = positive(game, lambda x: (x.get('footprint') or {}).get('area_m2'))
    pa = positive(plateau, lambda x: x.get('area'))
    print('\n## Footprint: p5, p25, p50, p75, p95\n\n| metric | Game | PLATEAU |\n|---|---|---|')
    for label, g, p in [('Long side (m)', [x[0] for x in gd], [x[0] for x in pd]), ('Short side (m)', [x[1] for x in gd], [x[1] for x in pd]), ('Long / short', [a/b for a,b in gd], [a/b for a,b in pd]), ('Area (m²)', ga, pa)]:
        print(f'| {label} | {quantiles(g)} | {quantiles(p)} |')
    gr = [x['roof'] for x in game if isinstance(x.get('roof'), str) and x['roof'].lower() in ('flat', 'gable', 'hip', 'other')]
    pr = [x['flat'] for x in plateau if isinstance(x.get('flat'), (int, float)) and not isinstance(x['flat'], bool) and math.isfinite(x['flat']) and 0 <= x['flat'] <= 1]
    print('\n## Flat roofs\n\n| metric | Game | PLATEAU |\n|---|---:|---:|')
    print(f'| Flat share | {percent(sum(v.lower() in ("flat", "フラット") for v in gr), len(gr))} | {percent(sum(v >= .9 for v in pr), len(pr))} |')
    print('\nPLATEAU flat means at least 90% of measured roof area is flat; only buildings with measured roof surfaces are included.')
    ids = {x['facade'].get('texture_id', x['facade'].get('texture')) for x in game if isinstance(x.get('facade'), dict)}
    gc = game_colours(game, texture_means(ids))
    pc = [x['mean'] for x in textures if x.get('kind') == 'WallSurface' and len(x.get('size', [])) >= 2 and min(x['size']) >= 8 and isinstance(x.get('mean'), list) and len(x['mean']) >= 3]
    gs, ps = list(map(saturation, gc)), list(map(saturation, pc))
    print('\n## Wall colour saturation\n\n| HSV saturation | Game | PLATEAU |\n|---|---:|---:|')
    for label, lo, hi in [('<0.15', 0, .15), ('0.15–<0.30', .15, .30), ('≥0.30', .30, 1.01)]:
        print(f'| {label} | {percent(sum(lo <= s < hi for s in gs), len(gs))} | {percent(sum(lo <= s < hi for s in ps), len(ps))} |')
    print(f'\nGame: {len(game)-len(gr)} roof and {len(game)-len(gc)} facade records unavailable. Facade uses the procedural wall material with the largest estimated object-face area and its source texture mean (alpha > 200), multiplied by tint; an untextured material uses tint alone. PLATEAU: per WallSurface texture (at least 8×8 pixels), not per building. Lighting and shader effects are excluded.')


if __name__ == '__main__':
    main()
