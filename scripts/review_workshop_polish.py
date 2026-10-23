"""Package DX12 comparison screenshots without retouching colour/exposure."""
from __future__ import annotations
import hashlib
import json
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
RAW = ROOT / 'out/visual-reviews/workshop-polish'
DEST = ROOT / 'out/visual_review/legacy/workshop-polish-2026-10-09'


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def sheet(views: list[str], name: str, crop: tuple | None = None) -> None:
    cell_width = 800
    cell_height = round(cell_width * ((crop[3]-crop[1])/(crop[2]-crop[0]) if crop else 1080/1920))
    result = Image.new('RGB', (cell_width*2, (cell_height+34)*len(views)), '#eeeeee')
    draw = ImageDraw.Draw(result)
    font = ImageFont.truetype('C:/Windows/Fonts/arial.ttf', 21)
    for row, view in enumerate(views):
        for col, phase in enumerate(('before', 'after')):
            with Image.open(RAW / phase / (view+'.png')) as source:
                image = source.convert('RGB')
                if crop:
                    image = image.crop(crop)
                image = image.resize((cell_width, cell_height), Image.Resampling.LANCZOS)
            x, y = col*cell_width, row*(cell_height+34)
            result.paste(image, (x, y))
            draw.text((x+10,y+cell_height+5), f'{phase.upper()} / {view} / revision {3+col}',
                      font=font, fill='#222222')
    result.save(DEST / name, quality=94, subsampling=0)


def main() -> None:
    DEST.mkdir(parents=True, exist_ok=True)
    manifests = {}
    for phase in ('before', 'after'):
        data = json.loads((RAW / phase / 'capture-manifest.json').read_text(encoding='utf-8-sig'))
        assert data['slot'] == 15 and len(data['captures']) == 12
        assert data['revision'] == (3 if phase=='before' else 4)
        assert len({capture['view'] for capture in data['captures']}) == 12
        assert digest(Path(data['executable'])) == data['executable_sha256']
        for shader, expected in data['shaders'].items():
            assert digest(Path(data['executable']).parent / 'shaders' / shader) == expected
        for capture in data['captures']:
            assert digest(Path(capture['file'])) == capture['sha256']
            with Image.open(capture['file']) as image:
                assert image.size == (1920,1080)
        manifests[phase] = data
    for before, after in zip(manifests['before']['captures'], manifests['after']['captures']):
        assert (before['view'], before['camera'], before['hour']) == (after['view'],after['camera'],after['hour'])
        # Only the output directory differs. All rendering/camera arguments match.
        assert before['arguments'][1:] == after['arguments'][1:]
    sheet(['three-quarter-day','three-quarter-night'], 'comparison.jpg', (540,120,1380,950))
    sheet(['front-day','front-night'], 'front-comparison.jpg', (280,0,1640,1080))
    sheet(['street-day','street-night'], 'street-comparison.jpg', (170,170,1760,880))
    sheet(['rear-day','three-quarter-closed'], 'rear-and-closed.jpg')
    sheet(['left-day','right-day','roof-day','rear-night'], 'additional-angles.jpg')
    files = [
        'engine/assets/industrial_small.cpp','engine/assets/industrial_small.h',
        'engine/assets/growable_buildings.cpp','engine/graphics/asset_preview.cpp',
        'engine/graphics/road_render.h','engine/graphics/street_lighting.h',
        'shaders/basic.hlsl','shaders/reference_workshop_lighting.hlsli','cmake/MetroplexShaders.cmake',
        'tools/industrial_rebuild_review.cpp','tests/asset_preview_tests.cpp',
        'tests/asset_command_tests.cpp','tests/kansa_building_rebuild_tests.cpp',
        'assets_source/textures/buildings/textures.manifest',
        'assets_source/textures/buildings/industrial_workshop_interior_daynight_v01.png',
        'assets_source/textures/buildings/industrial_workshop_interior_daynight_v01.prompt.txt',
        'assets_source/projects/buildings/repair-workshop.massetproj',
        'assets_source/projects/buildings/archive/repair-workshop-revision2.massetproj',
        'scripts/capture_workshop_interior_proof.ps1','scripts/review_workshop_polish.py',
        'assets_source/projects/buildings/archive/repair-workshop-revision3.massetproj',
        'engine/graphics/growable_building_mesh.cpp',
        'references/docs_archive/workshop_polish_20261009.md',
        'out/dev-check/build-20261009T135340Z-2a6771ca.log',
        'out/dev-check/build-20261009T135340Z-2a6771ca.log.summary.json',
        'out/dev-check/workshop-polish-related-final.log',
        'build/web-ui-release/out/industrial-rebuild-review/factory-15-metrics.txt',
    ]
    generated = {
        'a':'exec-af9ac8a0-8e9a-4327-b606-247452defd3a.png',
        'b':'exec-fe86068b-410d-4a9c-9712-c3264a2a9664.png',
        'c':'exec-b9bb6701-473b-4e91-961d-9d8beab535fd.png',
    }
    generated_root=Path('C:/Users/toru3700X/.codex/generated_images/01a11faa-0fab-7a62-b844-e333ecce9227')
    origins={}
    for variant in 'abc':
        prefix=f'assets_source/textures/buildings/industrial_workshop_rooms_{variant}_v02'
        files.extend([prefix+'.png',prefix+'.prompt.txt'])
        origin=generated_root/generated[variant]
        assert digest(origin)==digest(ROOT/(prefix+'.png')), 'Generated pixels must be preserved'
        with Image.open(ROOT/(prefix+'.png')) as image:
            assert image.size==(1254,1254)
        origins[variant]={'generation_output':str(origin),'sha256':digest(origin)}
    with Image.open(ROOT / files[-2]) as atlas:
        atlas_size = atlas.size
    evidence = {
        'specimen': 'Repair Workshop / slot 15', 'before_revision':3, 'after_revision':4,
        'backend':'DX12 / web-ui-release', 'capture_resolution':[1920,1080],
        'comparison_processing':'Same fixed crop and Lanczos resize for both sides; no colour/exposure edits',
        'camera':'quality-audit-fit; original appearance; estate front/rear or house-eye as recorded',
        'texture':{'generation':'built-in ImageGen','origins':origins,'size':atlas_size,'layout':'office/workshop columns, day/night rows',
                   'gpu_size':[512,512],'extra_gpu_bytes_including_mips':4194300,'new_atlases':3},
        'source_files':{p:digest(ROOT/p) for p in files},
        'comparison_files':{p.name:digest(p) for p in sorted(DEST.glob('*.jpg'))},
        'captures':manifests,
        'limitations':['Shallow UV parallax, not full ray-box interior mapping.',
                       'Six room layouts; repeated uses share layouts across facades.',
                       'Rear workshop plate is occluded naturally at oblique bay views.',
                       'Camera restrictions and per-instance GPU timing were not implemented/measured.'],
    }
    (DEST / 'evidence-manifest.json').write_text(json.dumps(evidence,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print('PASS: 24 native captures, matched camera/hour, 5 comparison sheets, source and atlas hashes')


if __name__ == '__main__':
    main()
