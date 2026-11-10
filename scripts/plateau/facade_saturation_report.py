#!/usr/bin/env python3
"""Report dominant-facade saturation in a building-stats JSONL dump.

Wall area is a proxy: bounding-box perimeter times height including attachments,
not the actual area of the selected material. The dump does not contain spec IDs;
when present in a newer dump, spec_id is reported, otherwise it is unknown.
Colors use the same source-image mean and tint calculation as compare.py.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import sys

from compare import game_colours, number, read_jsonl, saturation, texture_means
from spec_palette_audit import SPECS, resolved, walls, rgb, colours
import json
import subprocess

TEXTURE_BY_FINISH = {
    'mortar': 'wall_mortar_light_01', 'sprayed-plaster': 'wall_sprayed_mortar_japan_02',
    'fibre-siding': 'japan_house_refine_siding_warmwhite_v01',
    'metal-siding': 'roof_metal_folded_factory_01', 'board': '', 'brick': '',
    'ceramic-tile': 'wall_small_tile_japan_02', 'exposed-concrete': 'concrete001',
    'precast': 'concrete001', 'curtain': '',
}
PALETTE = ((1, 1, 1), (1.03, .98, .92), (.91, .96, 1.02), (1.02, 1, .94))


def candidate_index():
    # A candidate is only a color/finish match, never proof of spec identity.
    index = defaultdict(set)
    for path in sorted(SPECS.glob('*.json')):
        spec = json.loads(path.read_text(encoding='utf-8-sig'))
        full = resolved(spec)
        variants = full.get('variants', 0)
        for value, finish_value in walls(spec):
            for finish in colours(finish_value):
                if finish not in TEXTURE_BY_FINISH:
                    continue
                base = rgb(value, finish)
                for i in range(-1, variants):
                    tint = (1, 1, 1) if i < 0 else PALETTE[i % 4]
                    shade = 1 if i < 0 else 1 - .035 * (i // 4)
                    key = (TEXTURE_BY_FINISH[finish], *(round(min(1, base[c] * tint[c] * shade), 4) for c in range(3)))
                    index[key].add(spec['id'])
    return index


def replay_index(revision):
    """Map old facade colors to possible new colors; never infer a spec ID."""
    root = SPECS.parents[2]
    changed = set(subprocess.check_output(
        ['git', '-C', str(root), 'diff', '--name-only', revision, '--',
         'assets_source/buildings/specs'], text=True, encoding='utf-8').splitlines())
    index = defaultdict(set)
    for path in sorted(SPECS.glob('*.json')):
        new = json.loads(path.read_text(encoding='utf-8-sig'))
        relative = path.relative_to(root).as_posix()
        old = json.loads(subprocess.check_output(
            ['git', '-C', str(root), 'show', f'{revision}:{relative}'],
            text=True, encoding='utf-8')) if relative in changed else new
        before, after = list(walls(old)), list(walls(new))
        if len(before) != len(after) or resolved(old).get('variants', 0) != resolved(new).get('variants', 0):
            raise ValueError(f'{relative}: wall choices or appearance count changed; cannot replay')
        for (old_color, old_finish), (new_color, new_finish) in zip(before, after):
            if old_finish != new_finish:
                raise ValueError(f'{relative}: finish changed; cannot replay')
            for finish in colours(old_finish):
                if finish not in TEXTURE_BY_FINISH:
                    continue
                texture = TEXTURE_BY_FINISH[finish]
                a, b = rgb(old_color, finish), rgb(new_color, finish)
                for i in range(-1, resolved(old).get('variants', 0)):
                    tint = (1, 1, 1) if i < 0 else PALETTE[i % 4]
                    shade = 1 if i < 0 else 1 - .035 * (i // 4)
                    before_tint = tuple(round(min(1, a[c] * tint[c] * shade), 4) for c in range(3))
                    after_tint = tuple(min(1, b[c] * tint[c] * shade) for c in range(3))
                    index[(texture, *before_tint)].add(after_tint)
    return index


def main():
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dump', type=Path)
    parser.add_argument('--baseline-revision', help='estimate tint-only edits against this Git revision')
    args = parser.parse_args()
    records = list(read_jsonl(args.dump))
    ids = {f.get('texture_id', f.get('texture')) for r in records
           if isinstance((f := r.get('facade')), dict)}
    means = texture_means(ids)
    counts = [0, 0, 0]
    areas = [0., 0., 0.]
    groups = Counter()
    candidates = Counter()
    matched = 0
    index = candidate_index()
    missing_area = 0
    for record in records:
        colours = game_colours([record], means)
        if not colours:
            continue
        s = saturation(colours[0])
        band = 0 if s < .15 else 1 if s < .30 else 2
        counts[band] += 1
        width = number(record.get('w'))
        depth = number(record.get('d'))
        height = number(record.get('height_incl_attachments_m', record.get('height_m')))
        if width and depth and height:
            areas[band] += 2 * (width + depth) * height
        else:
            missing_area += 1
        if band:
            facade = record['facade']
            groups[(facade.get('texture', ''), record.get('spec_id') or '(unknown)')] += 1
            tint = facade.get('tint')
            if isinstance(tint, list) and len(tint) >= 3:
                key = (facade.get('texture', ''), *(round(v, 4) for v in tint[:3]))
                found = index.get(key, set())
                if found:
                    matched += 1
                    for spec in found:
                        candidates[(key[0], spec)] += 1
    total, area = sum(counts), sum(areas)
    print(f'Records: {len(records)}; measured: {total}; missing facade: {len(records)-total}; missing area proxy: {missing_area}')
    print('Band | buildings | area proxy')
    for label, n, a in zip(('<0.15', '0.15–<0.30', '>=0.30'), counts, areas):
        print(f'{label} | {n} ({100*n/total:.1f}%) | {a:.0f} ({100*a/area:.1f}%)' if total and area else f'{label} | {n} | {a:.0f}')
    print('\nTexture | spec ID | buildings with S >= 0.15')
    for (texture, spec), n in groups.most_common():
        print(f'{texture or "(untextured)"} | {spec} | {n}')
    print(f'\nCandidate texture/spec matches: {matched} high-saturation buildings matched at least one candidate; counts overlap and are not actual spec frequencies.')
    print('Texture | possible spec ID | matching buildings (overlapping)')
    for (texture, spec), n in candidates.most_common():
        print(f'{texture or "(untextured)"} | {spec} | {n}')
    print('\nUnknown spec IDs cannot be recovered from texture and tint alone. Candidate matching covers declared wall choices and appearance palettes, not every possible generated transformation. Area proxy uses the whole bounding box, not measured wall faces.')
    if args.baseline_revision:
        replay = replay_index(args.baseline_revision)
        lower, upper = [0] * 3, [0] * 3
        area_lower, area_upper = [0.] * 3, [0.] * 3
        matched = unknown_area = 0
        for record in records:
            f = record.get('facade') or {}
            tint = f.get('tint')
            if not isinstance(tint, list) or len(tint) < 3:
                continue
            texture = f.get('texture', '')
            mean = means.get(texture, [255, 255, 255] if texture == '' else None)
            if mean is None:
                continue
            key = (texture, *(round(v, 4) for v in tint[:3]))
            options = replay.get(key)
            if options:
                matched += 1
            else:
                # Unknown matches could belong to an edited spec; all bands remain possible.
                options = ()
            bands = set()
            for option in options:
                s = saturation([mean[c] * option[c] for c in range(3)])
                bands.add(0 if s < .15 else 1 if s < .30 else 2)
            if not bands:
                bands = {0, 1, 2}
            width, depth = number(record.get('w')), number(record.get('d'))
            height = number(record.get('height_incl_attachments_m', record.get('height_m')))
            weight = 2 * (width + depth) * height if width and depth and height else 0
            unknown_area += not bool(weight)
            for band in bands:
                upper[band] += 1
                area_upper[band] += weight
            if len(bands) == 1:
                band = next(iter(bands))
                lower[band] += 1
                area_lower[band] += weight
        print(f'\nTint-only replay against {args.baseline_revision}: {matched}/{total} matched, {unknown_area} without area proxy.')
        print('Bounds assume the same selected spec, wall, texture and appearance; candidate matches can be incomplete. This is not a new dump.')
        print('Band | building % bounds | area proxy % bounds')
        for label, low, high, alow, ahigh in zip(('<0.15', '0.15–<0.30', '>=0.30'), lower, upper, area_lower, area_upper):
            if total and area:
                print(f'{label} | {100*low/total:.2f}–{100*high/total:.2f} | {100*alow/area:.2f}–{100*ahigh/area:.2f}')


if __name__ == '__main__':
    main()
