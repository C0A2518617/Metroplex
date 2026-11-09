"""Build-time mesh baking and fail-closed display-pixel acceptance.

GPU capture runs only after compilation. A rejected or unavailable candidate is
not installed. Cached results include the executable, shaders and evaluator.
This first production adapter supports the static residential bicycle; houses
are exported for investigation but are never silently certified by this adapter.
"""
import argparse
from dataclasses import asdict
import hashlib
import html
import itertools
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import gzip
import time
import zlib

from lod_quality import Limits, compare, read_bmp

ROOT = Path(__file__).resolve().parents[1]
POLICY = dict(version=3, scales=[2., 3., 4., 6., 16., 64.], yaw=[0., math.pi/2, math.pi, 3*math.pi/2],
              pitch=[0., .7, 1.4], hour=[13.5, 22.], projection=[0, 1],
              culling=[0,1],fade_distance=[0.,240.],
              phases=[(0.,0.),(.33,.67),(.67,.33)], rotation=.37,
              limits=asdict(Limits()))


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fnv(data):
    value = 1469598103934665603
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & ((1 << 64)-1)
    return value


def run(command, log, env=None):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    with log.open('w', encoding='utf-8') as output:
        subprocess.run([str(x) for x in command], stdout=output, stderr=subprocess.STDOUT,
                       check=True, timeout=240, env=env, startupinfo=startup)


def capture(command, log, directory, env, expected_frames):
    startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW
    started=time.monotonic();completed=0
    with log.open('w',encoding='utf-8') as output:
        process=subprocess.Popen([str(x) for x in command],stdout=output,stderr=subprocess.STDOUT,env=env,startupinfo=startup)
        try:
            while True:
                finished=process.poll()
                for marker in directory.glob('*.ready'):
                    bitmap=marker.with_suffix('.bmp')
                    temporary=marker.with_suffix('.gz.tmp')
                    temporary.write_bytes(gzip.compress(bitmap.read_bytes(),compresslevel=1,mtime=0))
                    temporary.replace(bitmap.with_suffix('.bmp.gz'))
                    bitmap.unlink();marker.unlink()
                    completed+=1
                    if completed%1000==0:print(f'LOD captures {completed}/{expected_frames}',flush=True)
                if finished is not None:break
                timeout=max(240,expected_frames*.15)
                if time.monotonic()-started>timeout:raise subprocess.TimeoutExpired(command,timeout)
                time.sleep(.1)
            if process.returncode:raise subprocess.CalledProcessError(process.returncode,command)
        finally:
            if process.poll() is None:process.kill();process.wait()


def preview_png(source, target):
    width,height,pixels=read_bmp(source)
    raw=b''.join(b'\0'+bytes(itertools.chain.from_iterable(pixels[y*width:(y+1)*width])) for y in range(height))
    def chunk(kind,data):return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data)&0xffffffff)
    target.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,2,0,0,0))+
                       chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b''))


def write_json(path, data):
    temporary = path.with_suffix('.tmp')
    temporary.write_text(json.dumps(data, ensure_ascii=False, indent=2, allow_nan=False), encoding='utf-8')
    temporary.replace(path)


def dependency_files(runtime, exact=False):
    return [runtime/'shaders'/s for s in ('basic_vs.cso','aerial_authored_ps.cso','authored_opaque_ps.cso')] + [
        runtime/f'assets/textures/bc7/buildings/{i}.dds' for i in (() if exact else (179,180,181))] + [
        runtime/'assets/textures/buildings/textures.manifest',runtime/'metroplex.exe']


def certificate_limit(results):
    """A contiguous tested range, with visible evidence for EVERY view/scale.

    A larger passing scale cannot bridge a failed smaller scale. Blank raster
    samples alone never justify a certificate, even if their RGB error is zero.
    """
    accepted = 0.
    for scale in POLICY['scales']:
        rows = [r for r in results if r['ppm'] == scale]
        expected = len(POLICY['yaw'])*len(POLICY['pitch'])*len(POLICY['hour'])*len(POLICY['projection'])*len(POLICY['culling'])*len(POLICY['fade_distance'])*len(POLICY['phases'])
        if len(rows) != expected or not all(r['passed'] for r in rows):
            break
        if len({(r['view'],r['phase']) for r in rows}) != expected:
            break
        groups = {}
        for r in rows:
            groups.setdefault(r['view'], []).append(r)
        if len(groups) != expected//len(POLICY['phases']) or any(
                not any(r['source_contrast_mass'] > 0 for r in group) for group in groups.values()):
            break
        accepted = scale
    return accepted


def stage(binary, destination):
    runtime = destination/'runtime'
    runtime.mkdir()
    shutil.copy2(binary/'metroplex_lod_bake_probe.exe', runtime)
    shutil.copy2(binary/'metroplex.exe', runtime)
    shutil.copytree(binary/'shaders', runtime/'shaders')
    # The renderer consumes staged BC7 slices. Do not copy all high-resolution
    # authoring PNGs into every cache entry merely to render one small prop.
    shutil.copytree(binary/'assets/textures/bc7', runtime/'assets/textures/bc7')
    for category in ('buildings','roads','rail'):
        source=binary/'assets/textures'/category
        target=runtime/'assets/textures'/category;target.mkdir()
        for manifest in source.glob('*.manifest'):shutil.copy2(manifest,target)
    for dll in binary.glob('*.dll'):
        shutil.copy2(dll, runtime)
    exe = runtime/'metroplex_lod_bake_probe.exe'
    run([exe, 'bake', ROOT/'assets_source', destination/'data'], destination/'bake.log')
    manifest = runtime/'assets/textures/buildings/textures.manifest'
    original = (ROOT/'assets_source/textures/buildings/textures.manifest').read_text(encoding='utf-8-sig')
    ids = [int(line.split('|')[1]) for line in original.splitlines() if line.startswith('texture|')]
    # Only the six reserved certified-LOD slots must be free. The manifest also
    # carries sparse ids (procedural signs 1100+, fences 1300+, ground 1310+).
    if any(slot in ids for slot in range(177,183)):
        raise ValueError('reserved LOD slots 177..182 conflict with the source texture manifest')
    lines = []
    for offset, name in enumerate(('house-albedo','house-normal','house-emission',
                                   'bikes-albedo','bikes-normal','bikes-emission')):
        source = destination/'data'/(name+'.png')
        shutil.copy2(source, manifest.parent/source.name)
        texture_id = 177+offset
        lines.append(f'texture|{texture_id}|certified_lod_{name}|{source.name}|BaseColor|Metroplex|Generated LOD atlas|project-generated')
        run([ROOT/'build/tools/DirectXTex/texconv.exe','-nologo','-y','-f','BC7_UNORM_SRGB','-srgb',
             '-w','512','-h','512','-m','0','-dx10','-o',destination/'data',source],destination/(name+'.log'))
        shutil.copy2(source.with_suffix('.dds'),runtime/f'assets/textures/bc7/buildings/{texture_id-1}.dds')
    manifest.write_text(original.rstrip()+'\n'+'\n'.join(lines)+'\n',encoding='utf-8')
    return runtime


def evaluate(destination, variant='baked'):
    runtime = destination/'runtime'
    jobs, cases = [], []
    for si, ppm in enumerate(POLICY['scales']):
        for vi, (yaw,pitch,hour,projection,culling,fade_distance) in enumerate(itertools.product(
                POLICY['yaw'],POLICY['pitch'],POLICY['hour'],POLICY['projection'],POLICY['culling'],POLICY['fade_distance'])):
            for pi, (px,py) in enumerate(POLICY['phases']):
                name=f's{si}-v{vi}-p{pi}'
                cases.append(dict(name=name,view=vi,phase=pi,ppm=ppm))
                for representation in ('empty','source',variant):
                    jobs.append(f'{name}-{representation} bicycle {representation} {ppm} {pitch} {yaw} {hour} {POLICY["rotation"]} {projection} {px} {py} {culling} {fade_distance}')
    jobs_file=destination/f'jobs-{variant}.txt';captures_dir=destination/f'captures-{variant}'
    jobs_file.write_text('\n'.join(jobs),encoding='utf-8')
    capture([runtime/'metroplex_lod_bake_probe.exe','matrix',destination/'data',jobs_file,captures_dir],
        destination/f'capture-{variant}.log',captures_dir,dict(os.environ,LOCALAPPDATA=str(destination/'profile')),len(jobs))
    results=[]
    previous={}
    for case in cases:
        captures=[read_bmp(captures_dir/f'{case["name"]}-{representation}.bmp.gz') for representation in ('source',variant,'empty')]
        key=(case['ppm'],case['view'])
        result,error=compare(*captures, previous_error=previous.get(key))
        previous[key]=error
        results.append(dict(**case,**result))
    limit=min(6.,certificate_limit(results))
    # JSON has no Infinity. Preserve a failed metric as null, never as zero.
    results=[{k:(v if not isinstance(v,float) or math.isfinite(v) else None) for k,v in r.items()} for r in results]
    source=(destination/'data/bicycle-source.mesh').read_bytes()
    candidate=(destination/f'data/bicycle-{variant}.mesh').read_bytes()
    _,source_vertices,source_indices,_=struct.unpack_from('<4I',source)
    _,candidate_vertices,candidate_indices,_=struct.unpack_from('<4I',candidate)
    resource_eligible=candidate_vertices<=source_vertices and candidate_indices<source_indices and len(candidate)<len(source)
    accepted=limit>=4 and resource_eligible
    if variant=='exact':
        views=len(POLICY['yaw'])*len(POLICY['pitch'])*len(POLICY['hour'])*len(POLICY['projection'])*len(POLICY['culling'])*len(POLICY['fade_distance'])
        accepted=resource_eligible and all(r['maximum_rgb']==0 for r in results) and all(
            any(r['view']==view and r['source_contrast_mass']>0 for r in results) for view in range(views))
    return dict(policy=POLICY,variant=variant,captures_dir=captures_dir.name,accepted=accepted,maximum_pixels_per_metre=limit,
                minimum_pixels_per_metre=2,resource_eligible=resource_eligible,
                source_geometry_bytes=len(source)-16,candidate_geometry_bytes=len(candidate)-16,
                comparisons=len(results),passed=sum(r['passed'] for r in results),results=results)


def publish(binary, destination, report):
    lod=binary/'assets/lod';lod.mkdir(exist_ok=True)
    proof=lod/'bicycle.proof'
    # Disable before replacing dependent files. A process starting partway
    # through publication retains its source mesh, never mismatched textures.
    if proof.exists():proof.unlink()
    if not report['accepted']:
        return
    runtime=destination/'runtime'
    exact=report['variant']=='exact'
    if exact:
        # Exact candidates use only the original slots. Never certify an arbitrary
        # stale/edited staged manifest that was not used by the capture matrix.
        shutil.copy2(ROOT/'assets_source/textures/buildings/textures.manifest',
                     binary/'assets/textures/buildings/textures.manifest')
    for source in ([] if exact else (runtime/'assets/textures/buildings').glob('*')):
        if source.name=='textures.manifest' or source.stem.startswith(('bikes-','house-')):
            shutil.copy2(source,binary/'assets/textures/buildings'/source.name)
    for i in ([] if exact else range(176,182)):
        shutil.copy2(runtime/f'assets/textures/bc7/buildings/{i}.dds',binary/f'assets/textures/bc7/buildings/{i}.dds')
    source=(destination/'data/bicycle-source.mesh').read_bytes()
    candidate=destination/f'data/bicycle-{report["variant"]}.mesh'
    shutil.copy2(candidate,lod/'bicycle.mesh')
    fields=['METROPLEX_LOD','3' if exact else '2','0' if exact else str(math.floor(report['maximum_pixels_per_metre']*16)),
            str(fnv(source[16:])),str(fnv(candidate.read_bytes()[16:]))]
    fields += [str(fnv(p.read_bytes())) for p in dependency_files(binary,exact)]
    temporary=proof.with_suffix('.tmp');temporary.write_text(' '.join(fields)+'\n',encoding='ascii');temporary.replace(proof)


def review_report(destination, report):
    worst=sorted(report['results'],key=lambda row:(row['maximum_rgb'],row['ppm'],row['foreground_pixels']),reverse=True)[:6]
    parts=['<!doctype html><html lang="ja"><meta charset="utf-8"><title>LOD品質判定</title>',
           '<style>body{background:#15202b;color:#eef;font:16px/1.6 system-ui;max-width:1100px;margin:32px auto}img{width:384px;image-rendering:auto}table{border-collapse:collapse}td,th{padding:8px;border:1px solid #567}</style>',
           '<h1>LOD・自動ベイクの品質判定</h1>',
           f'<p>{report["passed"]} / {report["comparisons"]} 比較が基準内。採用：{report["accepted"]}。</p>',
           '<p>不合格の候補は本番へインストールせず、元の立体形状を使用します。空の画像だけでは合格しません。</p>',
           f'<p>候補方式：{html.escape(report["variant"])}。exactは内部の不可視面だけを除去し、bakedは材質を画像へ転写します。</p>',
           '<p>昼夜・側面・上方・平行／透視投影・裏面カリング・部分フェード・サブピクセル位相を変更。本番シェーダ、384×384出力、2〜64 px/mで比較。exactは影にも軽量形状を使用し、画素の完全一致を要求します。</p>',
           '<p>画面全体ではなく、対象が変えた画素の集合で計算。色差は8bit RGBコード値。contrast massは背景とのコントラストを重みにした面積で、幾何学的なアルファ面積ではありません。</p>',
           '<table><tr><th>項目</th><th>上限</th></tr>']
    for key,value in report['policy']['limits'].items():parts.append(f'<tr><td>{html.escape(key)}</td><td>{value}</td></tr>')
    parts.append('</table>')
    for row in worst:
        name=row['name'];parts.append(f'<h2>{name}：{row["ppm"]} px/m、最大色差 {row["maximum_rgb"]}</h2><p>左：元モデル／右：候補</p>')
        for variant in ('source',report['variant']):
            stem=destination/report['captures_dir']/f'{name}-{variant}'
            if not stem.with_suffix('.png').exists():preview_png(stem.with_suffix('.bmp.gz'),stem.with_suffix('.png'))
            parts.append(f'<img src="{report["captures_dir"]}/{name}-{variant}.png" alt="{variant}">')
    parts.append('<p>有限個の試験であり、全ての視点・天候・画質設定で知覚できないことの証明ではありません。exactは元の頂点材質を保持します。bakedの未検証の雨天・詳細材質経路は元モデルへ戻します。住宅全体のベイクは未認証です。</p></html>')
    (destination/'report.html').write_text('\n'.join(parts),encoding='utf-8')


def input_fingerprint(binary):
    inputs=[binary/'metroplex_lod_bake_probe.exe',binary/'metroplex.exe',Path(__file__),ROOT/'scripts/lod_quality.py',
            ROOT/'assets_source/textures/buildings/textures.manifest',ROOT/'build/tools/DirectXTex/texconv.exe']
    inputs += sorted((binary/'shaders').glob('*.cso'))
    return hashlib.sha256(json.dumps([sha(p) for p in inputs]+[POLICY],sort_keys=True).encode()).hexdigest()


def cache_valid(destination, report, fingerprint):
    expected=math.prod(len(POLICY[k]) for k in ('scales','yaw','pitch','hour','projection','culling','fade_distance','phases'))
    # A failed/incomplete run is never a reusable quality decision.
    if (report.get('fingerprint')!=fingerprint or report.get('comparisons')!=expected or
            len(report.get('results',[]))!=expected or not report.get('artifacts')):
        return False
    for name,digest in report['artifacts'].items():
        path=(destination/name).resolve()
        if not path.is_relative_to(destination.resolve()) or not path.is_file() or sha(path)!=digest:
            return False
    return True


def installed_files(binary, report):
    files=dependency_files(binary,not report['accepted'] or report['variant']=='exact')
    if report['accepted']:
        files += [binary/'assets/lod/bicycle.mesh',binary/'assets/lod/bicycle.proof']
        if report['variant']!='exact':
            files += [binary/f'assets/textures/bc7/buildings/{i}.dds' for i in range(176,182)]
            files += [binary/'assets/textures/buildings'/f'{name}.png' for name in
                      ('house-albedo','house-normal','house-emission','bikes-albedo','bikes-normal','bikes-emission')]
    return files


def verify_publication(build, binary, destination, report, fingerprint):
    if not cache_valid(destination,report,fingerprint):
        raise ValueError('LOD evaluation is incomplete, stale or damaged')
    receipt=json.loads((build/'lod-publication.json').read_text(encoding='utf-8'))
    actual={str(p.relative_to(binary)):sha(p) for p in installed_files(binary,report)}
    if receipt!=dict(fingerprint=fingerprint,accepted=report['accepted'],installed=actual):
        raise ValueError('installed LOD dependencies differ from the evaluated publication')
    if not report['accepted'] and (binary/'assets/lod/bicycle.proof').exists():
        raise ValueError('rejected LOD must have no installed proof')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir',type=Path,default=ROOT/'build/web-ui-release')
    parser.add_argument('--force',action='store_true')
    parser.add_argument('--no-publish',action='store_true')
    parser.add_argument('--verify-only',action='store_true',help='Read-only release gate; never run captures or publish')
    args=parser.parse_args()
    build=args.build_dir.resolve();binary=build/'bin'
    cache=build/'lod-cache';destination=cache
    try:
        fingerprint=input_fingerprint(binary)
        destination=cache/fingerprint[:24]
        report_file=destination/'acceptance.json'
        if args.verify_only:
            report=json.loads(report_file.read_text(encoding='utf-8'))
            verify_publication(build,binary,destination,report,fingerprint)
            print('Current LOD evaluation and installed publication verified',flush=True)
            return 0
        cache.mkdir(exist_ok=True)
        cached=False
        if report_file.exists() and not args.force:
            report=json.loads(report_file.read_text(encoding='utf-8'))
            cached=cache_valid(destination,report,fingerprint)
        if cached:print('LOD acceptance cache hit',flush=True)
        else:
            if shutil.disk_usage(build).free < 512*1024*1024:
                raise ValueError('LOD validation needs at least 512 MiB of free workspace disk space')
            destination=Path(tempfile.mkdtemp(prefix=fingerprint[:12]+'-',dir=cache))
            print('Baking and evaluating LOD:',destination,flush=True)
            stage(binary,destination)
            # Chart seams can make a bake heavier than its source. Prefer a
            # proven exact surface reduction over installing a slower bake.
            source_size=(destination/'data/bicycle-source.mesh').stat().st_size
            bake_size=(destination/'data/bicycle-baked.mesh').stat().st_size
            report=evaluate(destination,'exact')
            report['baked_candidate_geometry_bytes']=bake_size-16
            report['baked_candidate_resource_eligible']=bake_size<source_size
            if not report['accepted'] and bake_size<source_size:report=evaluate(destination,'baked')
            report['fingerprint']=fingerprint
            files=list((destination/'data').glob('*.mesh'))+dependency_files(destination/'runtime')
            files += list((destination/'runtime/assets/textures/buildings').glob('*.png'))
            files += [destination/f'runtime/assets/textures/bc7/buildings/{i}.dds' for i in range(176,182)]
            report['artifacts']={str(p.relative_to(destination)):sha(p) for p in files}
            write_json(destination/'acceptance.json',report)
            canonical=cache/fingerprint[:24]
            if canonical.exists():
                if canonical.resolve().parent!=cache.resolve():raise ValueError('invalid cache root')
                canonical.rename(cache/(fingerprint[:24]+'.superseded-'+destination.name[-8:]))
            destination.rename(canonical);destination=canonical
        review_report(destination,report)
        if not args.no_publish:
            publish(binary,destination,report)
            write_json(build/'lod-publication.json',dict(fingerprint=fingerprint,accepted=report['accepted'],
                installed={str(p.relative_to(binary)):sha(p) for p in installed_files(binary,report)}))
        write_json(build/'lod-acceptance.json',dict(report=str(destination/'acceptance.json'),
            accepted=report['accepted'],variant=report['variant'],comparisons=report['comparisons'],passed=report['passed'],
            maximum_pixels_per_metre=report['maximum_pixels_per_metre']))
        print(f'LOD: {report["passed"]}/{report["comparisons"]} comparisons; '+
              ('accepted' if report['accepted'] else 'source fallback (quality gate rejected candidate)'),flush=True)
    except (OSError,ValueError,subprocess.SubprocessError,KeyError) as error:
        if args.verify_only:
            print('LOD release verification failed:',error,flush=True)
            return 1
        proof=binary/'assets/lod/bicycle.proof'
        if not args.no_publish and proof.exists():proof.unlink()
        write_json(build/'lod-acceptance.json',dict(accepted=False,error=str(error),diagnostics=str(destination)))
        print('LOD generation unavailable; source fallback:',error,flush=True)
        return 1
    return 0


if __name__=='__main__':raise SystemExit(main())
