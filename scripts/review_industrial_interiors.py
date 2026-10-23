"""Verify and package native factory screenshots; never retouch exposure/colour.

Run after both capture manifests are complete:
    python3 -B scripts/review_industrial_interiors.py
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[1]
SLOTS = (16, 17, 18, 19, 20, 21, 84, 85, 86, 87, 88, 89, 90)
NAMES = dict(zip(SLOTS, (
    'Light Fabrication', 'Local Warehouse', 'Assembly Works', 'Freight Processing',
    'Metro Foundry', 'Automated Plant', 'Sawtooth Textile Works',
    'Prepared Food Factory', 'Refrigerated Distribution Depot', 'Timber Processing Yard',
    'Urban Printing Works', 'Coatings Chemical Works', 'Metal Recovery Works',
)))
VIEWS = {
    'three-quarter-day': (12, 'three-quarter'), 'three-quarter-night': (21, 'three-quarter'),
    'front-day': (12, 'front'), 'front-night': (21, 'front'),
    'street-day': (12, 'street'), 'street-night': (21, 'street'),
    'rear-day': (12, 'rear'), 'left-day': (12, 'left'), 'right-day': (12, 'right'),
    'roof-day': (12, 'roof'), 'closed': (2, 'three-quarter'), 'evening': (20, 'three-quarter'),
}
BEFORE_VIEWS = tuple(VIEWS)[:4]
RESOLUTION = (1920, 1080)
SOURCE_FILES = (
    'engine/assets/industrial_small.cpp', 'engine/assets/industrial_small.h',
    'engine/assets/industrial_medium.cpp', 'engine/assets/industrial_medium.h',
    'engine/assets/industrial_heavy.cpp', 'engine/assets/industrial_heavy.h',
    'engine/assets/industrial_interiors.h', 'engine/assets/industrial_rebuilds.h',
    'engine/assets/growable_buildings.cpp', 'engine/assets/photo_building_sites.h',
    'engine/graphics/asset_preview.cpp', 'engine/graphics/road_render.h',
    'engine/graphics/street_lighting.h', 'engine/graphics/growable_building_mesh.cpp',
    'shaders/basic.hlsl', 'shaders/industrial_interior_lighting.hlsli',
    'cmake/MetroplexShaders.cmake', 'tools/industrial_rebuild_review.cpp',
    'tools/industrial_small_clearance.h', 'tools/industrial_medium_clearance.h',
    'tools/industrial_heavy_clearance.h', 'tests/asset_preview_tests.cpp',
    'assets_source/textures/buildings/textures.manifest',
    'scripts/capture_industrial_interiors.ps1', 'scripts/review_industrial_interiors.py',
)


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def rooted(value: str | Path) -> Path:
    path = Path(value)
    return path if path.is_absolute() else ROOT / path


def label(path: Path) -> str:
    try:
        return path.resolve().relative_to(ROOT).as_posix()
    except ValueError:
        return str(path.resolve())


def digest(path: Path) -> str:
    require(path.is_file(), f'Missing evidence file: {path}')
    hasher = hashlib.sha256()
    with path.open('rb') as source:
        for block in iter(lambda: source.read(1024 * 1024), b''):
            hasher.update(block)
    return hasher.hexdigest().upper()


def verify_hash(path: Path, expected: str) -> str:
    actual = digest(path)
    require(actual == expected.upper(), f'SHA256 mismatch: {path}')
    return actual


def read_json(path: Path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def png_size(path: Path) -> tuple[int, int]:
    with Image.open(path) as image:
        require(image.format == 'PNG', f'PNG required: {path}')
        size = image.size
        image.verify()
    return size


def rendering_arguments(capture: dict) -> list[str]:
    arguments = capture['arguments']
    outputs = [arg for arg in arguments if arg.startswith('--asset-utility-capture=')]
    require(len(outputs) == 1, f'Expected one capture-output argument: {capture["file"]}')
    return [arg for arg in arguments if not arg.startswith('--asset-utility-capture=')]


def read_captures(directory: Path, phase: str) -> tuple[dict, dict, dict]:
    manifest_path = directory / 'manifest.json'
    data = read_json(manifest_path)
    require(data['phase'] == phase and data['build'] == 'web-ui-release',
            f'Wrong phase or build: {manifest_path}')
    executable = rooted(data['executable'])
    verify_hash(executable, data['executable_sha256'])
    require(bool(data['shaders']), f'No captured shader hashes: {manifest_path}')
    for name, expected in data['shaders'].items():
        verify_hash(executable.parent / 'shaders' / name, expected)
    expected_views = BEFORE_VIEWS if phase == 'before' else tuple(VIEWS)
    expected_keys = {(slot, view) for slot in SLOTS for view in expected_views}
    indexed, native_files = {}, {}
    for capture in data['captures']:
        slot, view = capture['slot'], capture['view']
        key = (slot, view)
        require(key in expected_keys and key not in indexed, f'Unexpected/duplicate capture: {phase} {key}')
        hour, camera = VIEWS[view]
        revision = (2 if slot < 84 else 1) + (phase == 'after')
        require((capture['hour'], capture['camera'], capture['revision']) == (hour, camera, revision),
                f'Wrong specimen revision/time/camera: {phase} {key}')
        expected_arguments = [
            '--quality-kind=growable', f'--quality-index={slot}', '--quality-audit-fit',
            '--quality-appearance=original', f'--time-of-day={hour}',
        ]
        if camera == 'street':
            expected_arguments.append('--quality-house-eye')
        elif camera != 'three-quarter':
            expected_arguments.append(f'--quality-estate-view={camera}')
        require(rendering_arguments(capture) == expected_arguments, f'Unexpected render arguments: {phase} {key}')
        image = rooted(capture['file'])
        verify_hash(image, capture['sha256'])
        require(png_size(image) == RESOLUTION, f'Unexpected native capture size: {image}')
        # Also verify the original image written by the native renderer, before
        # the capture script copied it to the convenient factory/view filename.
        argument = next(arg for arg in capture['arguments'] if arg.startswith('--asset-utility-capture='))
        native_dir = rooted(argument.split('=', 1)[1].strip('"'))
        metadata_path = native_dir / 'asset_utility_capture.txt'
        metadata = dict(line.split('=', 1) for line in metadata_path.read_text(encoding='utf-8-sig').splitlines() if '=' in line)
        require(metadata.get('document_name') == NAMES[slot] and metadata.get('specimen_index') == str(slot)
                and metadata.get('hour') == str(hour), f'Native specimen metadata mismatch: {metadata_path}')
        require((metadata.get('width'), metadata.get('height')) == ('1920', '1080'),
                f'Native resolution metadata mismatch: {metadata_path}')
        native_image = native_dir / metadata['file']
        verify_hash(native_image, capture['sha256'])
        native_files[label(metadata_path)] = digest(metadata_path)
        native_files[label(native_image)] = capture['sha256'].upper()
        for log in ('stdout.log', 'stderr.log'):
            if (native_dir / log).is_file():
                native_files[label(native_dir / log)] = digest(native_dir / log)
        indexed[key] = capture
    require(set(indexed) == expected_keys,
            f'Incomplete {phase} capture set; missing: {sorted(expected_keys - set(indexed))}')
    return data, indexed, native_files


def generation_evidence(path: Path) -> list[dict]:
    generations = read_json(path)
    require(len(generations) == len(SLOTS) and {item['slot'] for item in generations} == set(SLOTS),
            'Generation manifest must contain exactly the 13 factories')
    result = []
    for item in sorted(generations, key=lambda value: SLOTS.index(value['slot'])):
        slot = item['slot']
        require(item['textureId'] == 131 + SLOTS.index(slot), f'Wrong atlas texture ID: {slot}')
        original, workspace = rooted(item['generatedOriginal']), rooted(item['workspaceFile'])
        original_hash = digest(original)
        verify_hash(workspace, original_hash)
        verify_hash(ROOT / 'build/web-ui-release/bin/assets/textures/buildings' / workspace.name,
                    original_hash)
        dimensions = png_size(original)
        require(png_size(workspace) == dimensions and dimensions[0] == dimensions[1],
                f'Original/workspace atlas dimensions differ or atlas is not square: {slot}')
        if 'dimensions' in item:
            require(list(dimensions) == item['dimensions'], f'Generation dimensions differ from manifest: {slot}')
        prompt = workspace.with_suffix('.prompt.txt')
        prompt_text = prompt.read_text(encoding='utf-8-sig')
        require(item['prompt'].strip() in prompt_text, f'Prompt does not match generation record: {slot}')
        result.append({
            'slot': slot, 'slug': item['slug'], 'texture_id': item['textureId'],
            'generated_original': label(original), 'workspace_file': label(workspace),
            'original_sha256': original_hash, 'workspace_sha256': digest(workspace),
            'dimensions': list(dimensions), 'prompt_file': label(prompt), 'prompt_sha256': digest(prompt),
        })
    return result


def artifact_hashes() -> tuple[dict, dict]:
    projects, archives = {}, {}
    project_root = ROOT / 'assets_source/projects/buildings'
    for slot in SLOTS:
        slug = NAMES[slot].lower().replace(' ', '-')
        project = project_root / f'{slug}.massetproj'
        projects[label(project)] = digest(project)
        previous = 2 if slot < 84 else 1
        archive = project_root / 'archive' / f'{slug}-revision{previous}.massetproj'
        archives[label(archive)] = digest(archive)
    # Seven original factories, two subsequent workshop revisions, and the
    # thirteen revisions replaced by this round of photo interiors: 22 files.
    for slot in (15, 16, 17, 18, 19, 20, 21):
        name = 'repair-workshop' if slot == 15 else NAMES[slot].lower().replace(' ', '-')
        archive = project_root / 'archive' / f'{name}-revision1.massetproj'
        archives[label(archive)] = digest(archive)
    for revision in (2, 3):
        archive = project_root / 'archive' / f'repair-workshop-revision{revision}.massetproj'
        archives[label(archive)] = digest(archive)
    require(len(projects) == 13 and len(archives) == 22, 'Wrong project/archive evidence count')
    for filename, expected in (projects | archives).items():
        relative = Path(filename).relative_to('assets_source')
        verify_hash(ROOT / 'build/web-ui-release/bin/assets' / relative, expected)
    return projects, archives


def font(size: int):
    for name in ('C:/Windows/Fonts/arial.ttf', 'DejaVuSans.ttf'):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def sheet(destination: Path, filename: str, title: str, cells: list[tuple[str, dict]],
          columns: int, cell_width: int) -> dict:
    cell_height = round(cell_width * RESOLUTION[1] / RESOLUTION[0])
    header, caption = 38, 30
    rows = (len(cells) + columns - 1) // columns
    image = Image.new('RGB', (columns * cell_width, header + rows * (cell_height + caption)), '#eeeeee')
    draw = ImageDraw.Draw(image)
    draw.text((12, 7), title, fill='#222222', font=font(22))
    placements = []
    for index, (phase, capture) in enumerate(cells):
        x = index % columns * cell_width
        y = header + index // columns * (cell_height + caption)
        with Image.open(rooted(capture['file'])) as native:
            reduced = native.convert('RGB').resize((cell_width, cell_height), Image.Resampling.LANCZOS)
        image.paste(reduced, (x, y))
        text = f"{phase.upper()} / ID {capture['slot']} / {capture['view']} / revision {capture['revision']}"
        draw.text((x + 8, y + cell_height + 5), text, fill='#222222', font=font(18))
        placements.append({'phase': phase, 'slot': capture['slot'], 'view': capture['view'],
                           'source': label(rooted(capture['file'])), 'source_sha256': capture['sha256'],
                           'rectangle': [x, y, cell_width, cell_height]})
    path = destination / filename
    image.save(path, quality=94, subsampling=0)
    return {'file': filename, 'sha256': digest(path), 'dimensions': list(image.size), 'cells': placements}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--after', default='out/visual-reviews/industrial-interiors/after')
    parser.add_argument('--before', default='out/visual-reviews/industrial-interiors/before')
    parser.add_argument('--destination', default='out/visual_review/legacy/industrial-interiors-2026-10-09')
    parser.add_argument('--generations', default='references/production_guides/industrial-interior-generations.json')
    parser.add_argument('--extra-source', action='append', default=[], help='Additional build/test log or source to hash; repeatable')
    args = parser.parse_args()
    before_dir, after_dir = rooted(args.before), rooted(args.after)
    before_manifest, before, before_native = read_captures(before_dir, 'before')
    after_manifest, after, after_native = read_captures(after_dir, 'after')
    for key, previous in before.items():
        current = after[key]
        require(rendering_arguments(previous) == rendering_arguments(current), f'Before/after argument mismatch: {key}')
    generations_path = rooted(args.generations)
    generations = generation_evidence(generations_path)
    projects, archives = artifact_hashes()
    source_files = {label(rooted(path)): digest(rooted(path)) for path in SOURCE_FILES + tuple(args.extra_source)}
    source_files[label(generations_path)] = digest(generations_path)
    for directory in (before_dir, after_dir):
        source_files[label(directory / 'manifest.json')] = digest(directory / 'manifest.json')
    # No output is created until all native captures and provenance pass.
    destination = rooted(args.destination)
    destination.mkdir(parents=True, exist_ok=True)
    sheets = []
    for slot in SLOTS:
        cells = [(phase, indexed[(slot, view)]) for view in ('front-day', 'front-night')
                 for phase, indexed in (('before', before), ('after', after))]
        sheets.append(sheet(destination, f'factory-{slot}-front-comparison.jpg',
                            f'ID {slot}: {NAMES[slot]} / before and after', cells, 2, 960))
        cells = [('after', after[(slot, view)]) for view in VIEWS]
        sheets.append(sheet(destination, f'factory-{slot}-all-angles.jpg',
                            f'ID {slot}: {NAMES[slot]} / all {len(VIEWS)} native views', cells, 3, 640))
    for start in range(0, len(SLOTS), 3):
        group = SLOTS[start:start + 3]
        cells = [('after', after[(slot, view)]) for slot in group
                 for view in ('three-quarter-day', 'three-quarter-night')]
        sheets.append(sheet(destination, f'overview-{start // 3 + 1}.jpg',
                            'Industrial interiors / native three-quarter day and night', cells, 2, 800))
        front_cells = [('after', after[(slot, view)]) for slot in group
                       for view in ('front-day', 'front-night')]
        sheets.append(sheet(destination, f'front-overview-{start // 3 + 1}.jpg',
                            'Industrial interiors / native front day and night', front_cells, 2, 800))
    covered = {(cell['slot'], cell['view']) for page in sheets for cell in page['cells'] if cell['phase'] == 'after'}
    require(covered == set(after), 'Contact sheets must display every after capture')
    evidence = {
        'schema_version': 1, 'source_snapshot_utc': datetime.now(timezone.utc).isoformat(),
        'backend': 'DX12 / web-ui-release', 'slots': list(SLOTS), 'capture_resolution': list(RESOLUTION),
        'counts': {'before_captures': len(before), 'after_captures': len(after),
                   'matched_pairs': len(before), 'atlases': len(generations), 'archives': len(archives), 'sheets': len(sheets)},
        'comparison_processing': 'Entire native frames, fixed equal-size Lanczos reduction; labels outside frames; no crop, colour or exposure edits.',
        'capture_validation': 'Exact slot/view sets; native PNG/copy/executable/shader hashes; metadata and argument equality except capture output directory.',
        'generations': generations, 'source_files': source_files,
        'project_files': projects, 'archive_files': archives,
        'native_capture_files': before_native | after_native,
        'sheets': sheets, 'captures': {'before': before_manifest, 'after': after_manifest},
        'limitations': [
            'This script verifies evidence provenance and coverage; aesthetic acceptance requires independent visual inspection.',
            'Photo interiors use shallow UV parallax, not full ray-box interior mapping.',
            'A factory reuses its two authored room layouts across apertures; physical furniture supplies additional depth.',
            'Source hashes describe the packaging-time workspace; capture binary and shader hashes are checked separately.',
            'No many-building GPU performance claim is made by this screenshot evidence.',
        ],
    }
    (destination / 'evidence-manifest.json').write_text(json.dumps(evidence, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f'PASS: {len(before)} before + {len(after)} after native captures; {len(before)} matched pairs; '
          f'{len(generations)} original atlases; {len(archives)} archives; {len(sheets)} contact sheets')
    print(label(destination / 'evidence-manifest.json'))


if __name__ == '__main__':
    main()
