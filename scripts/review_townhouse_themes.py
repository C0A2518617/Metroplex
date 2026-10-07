"""Reproduce six actual-mesh previews and contact sheet (Python + Pillow + Blender).
Run from repo root after building metroplex_townhouse_theme_review:
python3 scripts/review_townhouse_themes.py --output /tmp/townhouse-themes
Optional --fetch-textures uses normal Git LFS smudge without changing config.
"""
import argparse
import hashlib
import json
import subprocess
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
p = argparse.ArgumentParser()
p.add_argument('--output',type=Path,required=True)
p.add_argument('--binary',type=Path,default=Path('build/release/bin/metroplex_townhouse_theme_review'))
p.add_argument('--fetch-textures',action='store_true')
a = p.parse_args()
root = Path(__file__).resolve().parents[1]
out = a.output.resolve()
out.mkdir(parents=True,exist_ok=True)
subprocess.run([str(a.binary.resolve()),str(root/'assets_source'),str(out)],check=True)
manifest = [r.split('|') for r in (root/'assets_source/textures/buildings/textures.manifest').read_text().splitlines() if r.startswith('texture|')]
used = set()
for mesh in out.glob('townhouse-*.mesh'):
    with mesh.open() as f:
        n,_ = map(int,f.readline().split())
        used.update((int(f.readline().split()[8])>>24)&127 for _ in range(n))
textures = out/'textures'
textures.mkdir(exist_ok=True)
missing = []
for i in sorted(used-{0}):
    source = root/'assets_source/textures/buildings'/manifest[i-1][3]
    data = source.read_bytes()
    if data.startswith(b'version https://git-lfs') and a.fetch_textures:
        result = subprocess.run(['git','lfs','smudge',str(source.relative_to(root))],input=data,stdout=subprocess.PIPE,cwd=root)
        if result.returncode == 0: data = result.stdout
    if data.startswith(b'version https://git-lfs'):
        missing.append(source.name)
        continue
    # Validate/decode; fail visibly on corrupt/unauthorized asset responses.
    import io
    im = Image.open(io.BytesIO(data))
    im.save(textures/f'{i}.png')
subprocess.run(['blender','-b','-t','4','--python',str(root/'scripts/render_townhouse_themes.py'),'--',str(out)],check=True)
order = [('white-navy','White / navy'),('beige-brown','Beige / brown'),('gray-charcoal','Gray / charcoal'),('cream-mutedgreen','Cream / muted green'),('warmwhite-darkgray','Warm white / dark gray'),('weathered-lowchroma','Weathered / low chroma')]
sheet = Image.new('RGB',(1800,1520),'#eceeea')
draw = ImageDraw.Draw(sheet)
fontpath = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
font = ImageFont.truetype(fontpath,26)
small = ImageFont.truetype(fontpath,20)
draw.text((28,16),'Two Tone Townhouse | six semantic color themes',fill='#17242b',font=font)
draw.text((28,54),'CPU Cycles preview | actual built-in 44 mesh | identical daytime camera and lighting | not native DX12',fill='#445159',font=small)
for i,(name,label) in enumerate(order):
    img = Image.open(out/f'townhouse-{name}.png').convert('RGB')
    img.thumbnail((590,627))
    x,y = (i%3)*600+5,(i//3)*680+100
    sheet.paste(img,(x,y))
    draw.text((x+18,y+630),label,fill='#17242b',font=font)
footer = ('PARTIAL textures: color/material preview. Missing: ' + ', '.join(missing)) if missing else 'Albedo textures + authored paint tints. DX12 glass, emission and window schedules are not reproduced.'
draw.text((28,1480),footer,fill='#445159',font=small)
sheet.save(out/'townhouse-six-themes.png')
report = {'renderer':'Blender Cycles CPU','native_dx12':False,'missing_textures':missing,'used_texture_ids':sorted(used-{0}),'source_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip(),'files':{f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in sorted(out.glob('*.png'))}}
(out/'preview-evidence.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
