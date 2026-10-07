"""Render production lot meshes exported by metroplex_townhouse_lot_review.
Pass --before and --after directories exported at the two revisions.
One Library deliverable: townhouse-lot-comparison.png (other PNGs intermediate).
"""
import argparse, hashlib, json, subprocess, shutil
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
p=argparse.ArgumentParser()
p.add_argument('--before',type=Path,required=True)
p.add_argument('--after',type=Path,required=True)
p.add_argument('--output',type=Path,required=True)
p.add_argument('--fetch-textures',action='store_true')
p.add_argument('--reuse-renders',action='store_true')
a=p.parse_args(); root=Path(__file__).resolve().parents[1]; out=a.output.resolve();out.mkdir(parents=True,exist_ok=True)
for version,folder in [('before',a.before),('after',a.after)]:
    for size in ['narrow','roomy']:
        shutil.copyfile(folder/f'townhouse-{size}.mesh',out/f'townhouse-{version}-{size}.mesh')
manifest=[r.split('|') for r in (root/'assets_source/textures/buildings/textures.manifest').read_text().splitlines() if r.startswith('texture|')]
used=set()
for mesh in out.glob('*.mesh'):
    with mesh.open() as f:
        n,_=map(int,f.readline().split())
        for _ in range(n):
            row=f.readline().split(); flags=int(row[8])
            if flags&0x80000000: used.add((flags>>24)&127)
textures=out/'textures';textures.mkdir(exist_ok=True);missing=[]
for i in sorted(used-{0}):
    source=root/'assets_source/textures/buildings'/manifest[i-1][3];data=source.read_bytes()
    if data.startswith(b'version https://git-lfs') and a.fetch_textures:
        result=subprocess.run(['git','lfs','smudge',str(source.relative_to(root))],input=data,stdout=subprocess.PIPE,cwd=root)
        if result.returncode==0:data=result.stdout
    if data.startswith(b'version https://git-lfs'):missing.append(source.name);continue
    import io
    Image.open(io.BytesIO(data)).save(textures/f'{i}.png')
if not a.reuse_renders:
    subprocess.run(['blender','-b','-t','4','--python',str(root/'scripts/render_townhouse_lots.py'),'--',str(out)],check=True)
sheet=Image.new('RGB',(2000,2500),'#eceeea');d=ImageDraw.Draw(sheet)
font='/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf';large=ImageFont.truetype(font,28);small=ImageFont.truetype(font,20)
d.text((25,15),'Two Tone Townhouse | compact multifunctional lot | 2026-10-07',font=large,fill='#182830')
d.text((25,54),'CPU Cycles preview | actual production house / lot / road triangles | same daytime camera | not native DX12',font=small,fill='#34454a')
for row,size in enumerate(['narrow','roomy']):
    for col,version in enumerate(['before','after']):
        im=Image.open(out/f'townhouse-{version}-{size}.png').convert('RGB');sheet.paste(im,(col*1000,row*780+92))
        label=f'{version.upper()} | '+(('4.6 x 9.4 m: previous prototype, production clipped lot' if size=='narrow' else '11.2 x 9.4 m: previous prototype, production clipped lot') if version=='before' else ('4.6 x 9.4 m: entrance + cycles + rear garden' if size=='narrow' else '11.2 x 9.4 m: boundaries + shed + verified bay'))
        d.text((col*1000+20,row*780+802),label,font=small,fill='#182830')
for col,version in enumerate(['before','after']):
    sheet.paste(Image.open(out/f'townhouse-{version}-roomy-close.png').convert('RGB'),(col*1000,1652))
    d.text((col*1000+20,2362),f'{version.upper()} | storage / sliding-door apron / service-aisle detail',font=small,fill='#182830')
d.text((25,2437),'Roomy variant is opt-in only: normal placement keeps vehicle access disabled until the curb connection is verified.',font=small,fill='#34454a')
d.text((25,2468),('Missing textures: '+', '.join(missing)) if missing else 'Production albedo + paint. Road procedural materials approximated; DX12 glass, emission and post effects not reproduced.',font=small,fill='#34454a')
sheet.save(out/'townhouse-lot-comparison.png')
report={'native_dx12':False,'renderer':'Blender Cycles CPU','date':'2026-10-07','missing_textures':missing,'source_base_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip(),'files':{f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in sorted(out.glob('*.png'))},'meshes':{f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in sorted(out.glob('*.mesh'))}}
(out/'preview-evidence.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
