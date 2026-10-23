"""Opt-in actual-mesh bake trial, isolated from the installed game and user saves.

First build web-ui-release, then run with python3 and a NEW --output directory.
The normal game shaders, texture manifest, and player profile are never modified.
"""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import shutil
import statistics
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def report(output):
    """Keep captures at their original pixels; compose an HTML comparison."""
    labels = {'source': '元の詳細モデル', 'legacy': '低詳細（自転車は平面化前）',
              'flattened': '現行の汎用画像への平面化', 'baked': '実モデルの焼き込み試作'}
    parts = ['''<!doctype html><html lang="ja"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Metroplex 自動LOD試作</title><style>
body{font:16px/1.6 system-ui;background:#111a24;color:#e6edf4;max-width:1600px;margin:auto;padding:24px}
h1{font-size:26px}h2{margin-top:32px}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:12px}
figure{margin:0}img{width:100%;height:auto}a{color:#93ceff}td,th{padding:8px 18px;text-align:left;border-bottom:1px solid #435063}
</style><h1>実モデルからの自動LOD生成・試作比較</h1>
<p>通常プレイへは未適用。立体シェルへの局所ベイク試作です。三角形数は data/geometry.csv を参照してください。</p>
<p>都市全体のFPSではありません。固定カメラ、1280×720、品質0、culling無効、平行移動のみ。
元モデルもaerial材質経路で描画します。動的な室内表現・回転・移動時のLOD切替は未検証です。</p>''']
    perf = output / 'performance-summary.json'
    if perf.exists():
        rows = json.loads(perf.read_text(encoding='utf-8'))
        parts.append('<h2>専用シーン GPU時間</h2><table><tr><th>対象</th><th>方式</th><th>GPU ms</th><th>反復数</th></tr>')
        for asset, title in [('house', '住宅100棟'), ('bikes', '自転車512台')]:
            for variant, label in labels.items():
                values = [v['gpu_ms'] for k, v in rows.items()
                          if k.startswith(asset+'-') and k.endswith('-'+variant)]
                if values:
                    parts.append(f'<tr><td>{title}</td><td>{label}</td><td>{statistics.mean(values):.3f}</td><td>{len(values)}</td></tr>')
        parts.append('</table>')
    for asset, title in [('house', '住宅'), ('bikes', '自転車2台')]:
        for view, name in [('oblique', '斜め上'), ('side', '側面'), ('mid', '離れた視点'), ('night', '夜')]:
            parts.append(f'<h2>{title}：{name}</h2><div class="grid">')
            for variant, label in labels.items():
                src = f'visual/{asset}-{view}-{variant}/scene.png'
                if (output / src).exists():
                    parts.append(f'<figure><a href="{src}"><img loading="lazy" src="{src}" alt="{title} {name} {label}"></a><figcaption>{label}</figcaption></figure>')
            parts.append('</div>')
    parts.append('<p>追加BC7画像は住宅＋自転車で約2 MiB。詳しい条件と制限は docs/02_TECHNICAL.md を参照。</p></html>')
    (output / 'report.html').write_text('\n'.join(parts), encoding='utf-8')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(command, log, env=None):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    with log.open('w', encoding='utf-8') as stream:
        subprocess.run([str(x) for x in command], check=True, stdout=stream,
                       stderr=subprocess.STDOUT, startupinfo=startup, env=env)


def stage(output):
    output.mkdir(parents=True, exist_ok=False)
    binary = ROOT / 'build/web-ui-release/bin'
    runtime = output / 'runtime'
    runtime.mkdir()
    exe = runtime / 'metroplex_lod_bake_probe.exe'
    shutil.copy2(binary / exe.name, exe)
    shutil.copytree(binary / 'shaders', runtime / 'shaders')
    shutil.copytree(binary / 'assets/textures', runtime / 'assets/textures')
    for dll in binary.glob('*.dll'):
        shutil.copy2(dll, runtime / dll.name)
    cache = (ROOT / 'build/web-ui-release/CMakeCache.txt').read_text()
    dxc = next(line.split('=', 1)[1] for line in cache.splitlines()
               if line.startswith('METROPLEX_DXC_EXECUTABLE:FILEPATH='))
    run([dxc, '-T', 'ps_6_0', '-E', 'bakedProbePS',
         ROOT / 'tools/lod_bake_probe/material.hlsl', '-Fo', output / 'probe.cso'],
        output / 'shader.log')
    for name in ('aerial_authored_ps.cso', 'authored_opaque_ps.cso'):
        shutil.copy2(output / 'probe.cso', runtime / 'shaders' / name)
    run([exe, 'bake', ROOT / 'assets_source', output / 'data'], output / 'bake.log')
    manifest = runtime / 'assets/textures/buildings/textures.manifest'
    original = manifest.read_text(encoding='utf-8-sig')
    ids = [int(line.split('|')[1]) for line in original.splitlines()
           if line.startswith('texture|')]
    if sorted(ids) != list(range(1, 177)):
        raise RuntimeError('Probe requires the reviewed 176-slice source manifest; update reserved slots before retrying.')
    (output / 'original.manifest').write_text(original, encoding='utf-8')
    lines = []
    texture_bytes = 0
    converter = ROOT / 'build/tools/DirectXTex/texconv.exe'
    for offset, name in enumerate(('house-albedo', 'house-normal', 'house-emission',
                                   'bikes-albedo', 'bikes-normal', 'bikes-emission')):
        source = output / 'data' / (name + '.png')
        shutil.copy2(source, manifest.parent / source.name)
        texture_id = 177 + offset
        lines.append(f'texture|{texture_id}|probe_{name}|{source.name}|BaseColor|Metroplex|Actual mesh projection experiment|project-generated')
        run([converter, '-nologo', '-y', '-f', 'BC7_UNORM_SRGB', '-srgb', '-w', '512',
             '-h', '512', '-m', '0', '-dx10', '-o', output / 'data', source],
            output / (name + '-compress.log'))
        compressed = source.with_suffix('.dds')
        texture_bytes += compressed.stat().st_size - 148  # DDS header
        shutil.copy2(compressed, runtime / f'assets/textures/bc7/buildings/{texture_id-1}.dds')
    (output / 'baked.manifest').write_text(original.rstrip() + '\n' + '\n'.join(lines) + '\n', encoding='utf-8')
    metadata = {'exe_sha256': digest(exe), 'experimental_pixel_shader_sha256': digest(output / 'probe.cso'),
                'generated_file_sha256': {p.name: digest(p) for p in (output / 'data').glob('*')},
                'six_added_bc7_mip_bytes': texture_bytes, 'source_house_builtin_index': 37,
                'note': 'Translation-only local cage-bake comparator with an experimental shader; not a production certificate or city FPS result.'}
    (output / 'metadata.json').write_text(json.dumps(metadata, indent=2), encoding='utf-8')
    print('STAGED ' + str(output), flush=True)


def measure(output, suite):
    runtime = output / 'runtime'
    exe = runtime / 'metroplex_lod_bake_probe.exe'
    manifest = runtime / 'assets/textures/buildings/textures.manifest'
    env = dict(os.environ, LOCALAPPDATA=str(output / 'profile'))
    cases = []
    if suite == 'visual':
        for asset, distance in [('house', 28), ('bikes', 5)]:
            for name, factor, pitch, yaw, hour in [
                    ('oblique', 1, .8, .7, 13.5), ('side', 1, 1.4, 1.2, 13.5),
                    ('mid', 3, .8, .7, 13.5), ('night', 1, .8, .7, 22)]:
                variants = ('source', 'legacy', 'flattened', 'baked') if asset == 'bikes' else ('source', 'legacy', 'baked')
                for variant in variants:
                    cases.append((f'{asset}-{name}-{variant}', asset, variant, 1, distance*factor, pitch, yaw, hour))
    else:
        for asset, grid, distance in [('house', 10, 300), ('bikes', 16, 70)]:
            variants = ('source', 'legacy', 'flattened', 'baked') if asset == 'bikes' else ('source', 'legacy', 'baked')
            for index, variant in enumerate(variants * 2):
                cases.append((f'{asset}-{index}-{variant}', asset, variant, grid, distance, .8, .7, 13.5))
    results = {}
    try:
        for name, asset, variant, grid, distance, pitch, yaw, hour in cases:
            destination = output / suite / name
            print('START ' + suite + '/' + name, flush=True)
            shutil.copyfile(output / ('baked.manifest' if variant == 'baked' else 'original.manifest'), manifest)
            run([exe, 'render', output / 'data', asset, variant, destination,
                 grid, distance, pitch, yaw, hour, '--isolated'], output / (name + '.log'), env)
            summary = json.loads((destination / 'summary.json').read_text())
            rows = list(csv.DictReader((destination / 'frames.csv').open()))
            values = sorted(float(r['cpu_frame_ms']) for r in rows)
            summary['cpu_p99_ms'] = values[min(len(values)-1, int(len(values)*.99))]
            summary['frame_count'] = len(rows)
            results[name] = summary
            (output / (suite + '-summary.json')).write_text(json.dumps(results, indent=2), encoding='utf-8')
            print(json.dumps({'case':name, **summary}), flush=True)
    finally:
        shutil.copyfile(output / 'original.manifest', manifest)
        report(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--stage', action='store_true')
    parser.add_argument('--suite', choices=('visual', 'performance'))
    args = parser.parse_args()
    if not args.stage and not args.suite:
        parser.error('specify --stage or --suite')
    destination = args.output.resolve()
    if args.stage:
        stage(destination)
    if args.suite:
        measure(destination, args.suite)
