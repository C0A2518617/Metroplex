"""Deterministic, auditable full-view + corresponding region evidence. No AI image edits."""
import json
from pathlib import Path

JUDGE = {'model': 'gemini-3.8-flash', 'thinking_level': 'HIGH',
         'judge_policy': 'building-reference-flash-high-v5-detail'}
REGIONS = ('rooftop', 'atrium', 'windows', 'signage', 'storefront')


def validate_profile(profile):
    if not isinstance(profile, dict) or profile.get('version') != 1:
        raise ValueError('detail profile version=1 required')
    regions = profile.get('regions')
    if not isinstance(regions, dict) or set(regions) != set(REGIONS):
        raise ValueError('detail profile needs exactly five corresponding regions')
    for region in regions.values():
        for role in ('current', 'reference'):
            box = region.get(role) if isinstance(region, dict) else None
            if (not isinstance(box, list) or len(box) != 4 or
                    not all(type(x) in (int, float) and 0 <= x <= 1 for x in box) or
                    box[0] >= box[2] or box[1] >= box[3]):
                raise ValueError('region boxes must be normalized [left,top,right,bottom]')
    return profile


def approved(result, criteria):
    if not isinstance(result, dict) or any(result.get(k) != v for k, v in JUDGE.items()):
        return False
    evaluation = result.get('evaluation', {})
    if not isinstance(evaluation, dict):
        return False
    gate = result.get('gate', {})
    if (result.get('ok') is not True or not isinstance(gate, dict) or
            gate.get('passed') is not True or gate.get('advance') is not True or
            evaluation.get('verdict') != 'pass' or evaluation.get('comparable') is not True):
        return False
    for key, expected in (('criteria', set(criteria)), ('regions', set(REGIONS))):
        rows = evaluation.get(key)
        if (not isinstance(rows, list) or len(rows) != len(expected) or
                not all(isinstance(row, dict) and isinstance(row.get('id'), str) for row in rows) or
                {row['id'] for row in rows} != expected or any(row.get('status') != 'pass' for row in rows)):
            return False
    return True


def crop_box(profile, role, region, size):
    width, height = size
    return [0, 0, width, height] if region == 'full' else [
        round(value * (width if index % 2 == 0 else height))
        for index, value in enumerate(profile['regions'][region][role])]


def evidence(current, reference, profile_path, output, digest):
    from PIL import Image
    profile = validate_profile(json.loads(Path(profile_path).read_text(encoding='utf-8')))
    output = Path(output)
    output.mkdir(exist_ok=False)
    records = []
    pairs = {}
    for role, source in (('current', current), ('reference', reference)):
        with Image.open(source) as image:
            image = image.convert('RGB')
            for region in ('full', *REGIONS):
                box = crop_box(profile, role, region, image.size)
                if box[2] - box[0] < 32 or box[3] - box[1] < 32:
                    raise ValueError('region too small to assess')
                crop = image.crop(box)
                path = output / f'{role}-{region}.png'
                # Preserve source pixels; no warp, color correction, masking or invented detail.
                crop.save(path)
                records.append({'path': str(path.resolve()), 'role': role, 'region': region,
                                'source': str(Path(source).resolve()), 'source_sha256': digest(source),
                                'source_size': list(image.size), 'crop_box': box, 'sha256': digest(path)})
                pairs[(role, region)] = path.name
    rows = ''.join('<section><h2>'+region+'</h2><div>'+''.join(
        '<figure><figcaption>'+role+'</figcaption><img src="'+pairs[(role,region)]+'"></figure>'
        for role in ('reference','current'))+'</div></section>' for region in ('full', *REGIONS))
    (output/'comparison.html').write_text('<!doctype html><meta charset="utf-8"><title>Full + region comparison</title>'
        '<style>body{background:#252a30;color:#eee;font:16px system-ui}section{padding:12px}div{display:flex;gap:16px}'
        'figure{width:48%;margin:0}img{width:100%;max-height:620px;object-fit:contain}</style>'+rows, encoding='utf-8')
    return {'profile_sha256': digest(profile_path), 'images': records,
            'comparison': str((output/'comparison.html').resolve())}


def verify_evidence(record, profile_path, digest, expected_sources):
    from PIL import Image
    if not isinstance(record, dict) or not isinstance(record.get('images'), list):
        raise ValueError('detail evidence invalid')
    if digest(profile_path) != record.get('profile_sha256'):
        raise ValueError('detail profile changed')
    profile = validate_profile(json.loads(Path(profile_path).read_text(encoding='utf-8')))
    if not isinstance(expected_sources, dict) or set(expected_sources) != {'current', 'reference'}:
        raise ValueError('detail expected sources must be fixed current/reference')
    expected = {(role, region) for role in ('current', 'reference') for region in ('full', *REGIONS)}
    if (len(record['images']) != 12 or
            any(not isinstance(row, dict) or not isinstance(row.get('role'), str) or
                not isinstance(row.get('region'), str) for row in record['images']) or
            {(row['role'], row['region']) for row in record['images']} != expected):
        raise ValueError('detail evidence incomplete')
    sources, hashes, pixels = {}, {}, {}
    for role, path in expected_sources.items():
        sources[role] = Path(path).resolve()
        hashes[role] = digest(sources[role])
        with Image.open(sources[role]) as image:
            pixels[role] = image.convert('RGB')
        if digest(sources[role]) != hashes[role]:
            raise ValueError('detail source changed while verifying')
    for row in record['images']:
        required = {'path', 'role', 'region', 'source', 'source_sha256', 'source_size', 'crop_box', 'sha256'}
        if not required <= set(row):
            raise ValueError('detail evidence metadata missing')
        role, region = row['role'], row['region']
        if (not isinstance(row['source'], str) or Path(row['source']).resolve() != sources[role] or
                not isinstance(row['path'], str) or Path(row['path']).name != f'{role}-{region}.png'):
            raise ValueError('detail evidence source or view binding changed')
        if digest(row['path']) != row['sha256'] or hashes[role] != row['source_sha256']:
            raise ValueError('detail crop or source changed')
        image = pixels[role]
        box = crop_box(profile, role, region, image.size)
        if row['source_size'] != list(image.size) or row['crop_box'] != box:
            raise ValueError('detail crop geometry metadata changed')
        if box[2] - box[0] < 32 or box[3] - box[1] < 32:
            raise ValueError('detail crop too small')
        expected_crop = image.crop(box)
        with Image.open(row['path']) as actual:
            actual = actual.convert('RGB')
            if actual.size != expected_crop.size or actual.tobytes() != expected_crop.tobytes():
                raise ValueError('detail crop pixels do not match fixed source/profile')
        if digest(row['path']) != row['sha256']:
            raise ValueError('detail crop changed while verifying')
    for role in sources:
        if digest(sources[role]) != hashes[role]:
            raise ValueError('detail source changed while verifying')
