"""Bind final source, production exports and review images to one receipt."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'out/visual-reviews/industrial-rebuilds'
ARCHIVE = ROOT / 'out/visual_review/legacy/industrial-rebuilds-2026-10-09'
SLOTS = [15,16,17,18,19,20,21,84,85,86,87,88,89,90]
VIEWS = ['front','three-quarter','rear','left','right','roof','street','night']

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def sources():
    paths = [ROOT / 'CMakeLists.txt', ROOT / 'tools/industrial_rebuild_review.cpp']
    paths += list((ROOT / 'engine/assets').glob('industrial_*.*'))
    paths += list((ROOT / 'tools').glob('industrial_*_clearance.h'))
    paths += [ROOT / p for p in ['engine/assets/growable_buildings.cpp', 'engine/assets/photo_building_sites.h',
              'engine/building/direct_construction.h','engine/building/parcel_building.cpp',
              'engine/graphics/growable_building_mesh.cpp','engine/app/main.cpp']]
    paths += [ROOT / 'scripts' / p for p in ['review_industrial_rebuilds.py', 'capture_industrial_rebuilds.ps1', 'contact_industrial_rebuilds.py', 'industrial_evidence.py']]
    return {str(p.relative_to(ROOT)).replace('\\','/'): digest(p) for p in sorted(set(paths))}

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--freeze', action='store_true')
    parser.add_argument('--merge-foundations', action='store_true')
    args = parser.parse_args()
    frozen = OUT / 'frozen-source.json'
    if args.merge_foundations:
        old = json.loads((ROOT / 'out/visual-reviews/industrial-before-foundation/native-manifest.json').read_text(encoding='utf-8-sig'))
        new = json.loads((OUT / 'dx12-foundations/manifest.json').read_text(encoding='utf-8-sig'))
        assert len(old['captures']) == 112 and len(new['captures']) == 16
        replacements = {(c['slot'],c['view']):c for c in new['captures']}
        for c in old['captures']:
            key = (c['slot'],c['view'])
            if key in replacements:
                replacement = replacements[key]
                assert c['slot'] in [19,86]
                shutil.copyfile(replacement['file'],c['file'])
                c['sha256'] = replacement['sha256']
                c['executable_sha256'] = new['executable_sha256']
            else:
                c['executable_sha256'] = old['executable_sha256']
        old['prior_executable_sha256'] = old['executable_sha256']
        old['executable_sha256'] = new['executable_sha256']
        old['note'] = '19/86 recaptured after foundation fix; other 12 preserve the prior native capture, with identical final production mesh hashes checked in evidence-manifest.json.'
        (OUT / 'dx12/manifest.json').write_text(json.dumps(old,indent=2),encoding='utf-8')
        return
    if args.freeze:
        frozen.write_text(json.dumps(sources(), indent=2), encoding='utf-8')
        return
    assert json.loads(frozen.read_text()) == sources(), 'Source changed after final build/export freeze'
    native = json.loads((OUT / 'dx12/manifest.json').read_text(encoding='utf-8-sig'))
    exe = ROOT / 'build/web-ui-release/bin/metroplex.exe'
    assert native['executable_sha256'].lower() == digest(exe)
    assert len(native['captures']) == 112
    for c in native['captures']:
        assert digest(Path(c['file'])) == c['sha256'].lower()
    unchanged = {}
    if 'prior_executable_sha256' in native:
        previous = ROOT / 'out/visual-reviews/industrial-before-foundation'
        assert digest(previous / 'metroplex.exe') == native['prior_executable_sha256'].lower()
        for slot in SLOTS:
            if slot in [19,86]:
                continue
            unchanged[str(slot)] = {}
            for layer in ['near','compact','far']:
                name = f'factory-{slot}-{layer}.mesh'
                assert digest(previous/name) == digest(OUT/name), f'Unchanged model {slot} has different production mesh'
                unchanged[str(slot)][layer] = digest(OUT/name)
        for c in native['captures']:
            expected = native['executable_sha256'] if c['slot'] in [19,86] else native['prior_executable_sha256']
            assert c['executable_sha256'] == expected
    files = []
    for slot in SLOTS:
        files += [OUT / f'factory-{slot}-{view}-cpu.png' for view in VIEWS+['compact','far']]
        files += [OUT / 'dx12' / f'factory-{slot}-{view}.png' for view in VIEWS]
        files += [OUT / f'factory-{slot}-{layer}.mesh' for layer in ['near','compact','far']]
        files += [OUT / f'factory-{slot}-metrics.txt']
        files += [ARCHIVE / f'factory-{slot}-{kind}.jpg' for kind in ['native','cpu']]
        if slot < 84:
            files += [OUT / f'factory-{slot}-three-quarter-{kind}-cpu.png' for kind in ['before','comparison']]
            files += [ARCHIVE / f'factory-{slot}-comparison.jpg', OUT / f'factory-{slot}-before.mesh']
    names = [dict(line.split('=',1) for line in (OUT / f'factory-{s}-metrics.txt').read_text().splitlines())['name'] for s in SLOTS]
    for slot,name in zip(SLOTS,names):
        slug = name.lower().replace(' ','-')
        files.append(ROOT / f'assets_source/projects/buildings/{slug}.massetproj')
        if slot < 84:
            files.append(ROOT / f'assets_source/projects/buildings/archive/{slug}-revision1.massetproj')
    files += [OUT / 'texture-evidence.json', OUT / 'dx12/manifest.json', ARCHIVE / 'industrial-overview.jpg', ARCHIVE / 'native-overview.jpg']
    receipt = {'build':'web-ui-release','slots':SLOTS,'native_images':112,'cycles_images':140,'comparison_images':14,
               'sources':sources(),'executable_sha256':digest(exe), 'unchanged_prior_native_models':unchanged,
               'native_capture_note':native.get('note','All native captures use the final executable.'),
               'files':{str(p.relative_to(ROOT)).replace('\\','/'):digest(p) for p in files}}
    ARCHIVE.mkdir(parents=True,exist_ok=True)
    (ARCHIVE / 'evidence-manifest.json').write_text(json.dumps(receipt,indent=2),encoding='utf-8')
    print(f'Verified {len(files)} evidence files; frozen sources and native executable match.')

if __name__ == '__main__':
    main()
