"""Reproduce CPU views from the actual replacement-house production meshes.

Requires the built review target, Blender, Pillow and checked-out LFS textures.
Never fetches reference photos or calls external visual review services.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from PIL import Image, ImageDraw, ImageFont

p = argparse.ArgumentParser()
p.add_argument('--output', type=Path, default=Path('out/photo-detached'))
p.add_argument('--reuse-renders', action='store_true')
p.add_argument('--prepare-only', action='store_true',help='Prepare textures for already exported partial meshes, then stop')
p.add_argument('--binary', type=Path, default=Path('build/web-ui-release/bin/metroplex_photo_detached_review'))
args = p.parse_args()
repo = Path(__file__).resolve().parents[1]
out = args.output.resolve()
out.mkdir(parents=True,exist_ok=True)
if not args.reuse_renders:
    if not args.prepare_only:
        subprocess.run([str(args.binary.resolve()),str(repo/'assets_source'),str(out)],check=True)
    textures = {}
    for line in (repo/'assets_source/textures/buildings/textures.manifest').read_text().splitlines():
        fields = line.split('|')
        if fields[0]=='texture':
            textures[int(fields[1])] = fields[3]
    used = set()
    for path in out.glob('house-*.mesh'):
        with path.open() as stream:
            count,_ = map(int,stream.readline().split())
            for _ in range(count):
                used.add((int(stream.readline().split()[8])>>24)&127)
    (out/'textures').mkdir(exist_ok=True)
    for index in sorted(used-{0}):
        path = repo/'assets_source/textures/buildings'/textures[index]
        if path.read_bytes().startswith(b'version https://git-lfs'):
            raise RuntimeError(f'Production texture needs LFS checkout: {path}')
        Image.open(path).save(out/'textures'/f'{index}.png')
    if args.prepare_only:
        raise SystemExit(0)
    subprocess.run(['blender','-b','-t','4','--python',str(repo/'scripts/render_photo_detached.py'),'--',str(out)],check=True)

slots = (37,1,38,43)
names = ('Broad Charcoal Deck','Raised Entry Charcoal','White Loggia Charcoal','Lantern Gable')
dimensions = ('9.2 x 13.4 m','6.4 x 10.2 m','5.8 x 9.4 m','5.4 x 9.4 m')
font_path = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
font = ImageFont.truetype(font_path,27)
small = ImageFont.truetype(font_path,18)
sheet = Image.new('RGB',(2200,2000),'#e9edef')
draw = ImageDraw.Draw(sheet)
draw.text((24,14),'Four detached-house replacements | revision 2 | actual production meshes',font=font,fill='#182e35')
draw.text((24,52),'Matched front / three-quarter / rear | Blender Cycles CPU | Windows / DX12 unrun',font=small,fill='#344a50')
for col,(slot,name,size) in enumerate(zip(slots,names,dimensions)):
    draw.text((col*550+16,92),f'{slot}  {name}',font=small,fill='#182e35')
    draw.text((col*550+16,118),size,font=small,fill='#344a50')
    for row,view in enumerate(('front','three-quarter','rear')):
        source = Image.open(out/f'house-{slot}-{view}-cpu.png').convert('RGB')
        source.thumbnail((540,590))
        sheet.paste(source,(col*550+(550-source.width)//2,155+row*608))
draw.text((24,1968),'Photo descriptions verified by parent; dimensions, hidden plans and backs are authored assumptions.',font=small,fill='#344a50')
sheet.save(out/'four-houses-review.jpg',quality=93)
street = Image.new('RGB',(2200,740),'#e9edef')
sd = ImageDraw.Draw(street)
sd.text((24,14),'Street-level comparison | reference order 1 / 2 / 3 / 4',font=font,fill='#182e35')
sd.text((24,52),'Actual production meshes | Blender Cycles CPU | original photo comparison by parent',font=small,fill='#344a50')
for col,(slot,name) in enumerate(zip(slots,names)):
    source = Image.open(out/f'house-{slot}-street-cpu.png').convert('RGB')
    source.thumbnail((540,594))
    street.paste(source,(col*550+(550-source.width)//2,96))
    sd.text((col*550+16,706),f'{slot}  {name}',font=small,fill='#182e35')
street.save(out/'four-houses-street.jpg',quality=94)
lineup = Image.new('RGB',(2100,950),'#e9edef')
ld = ImageDraw.Draw(lineup)
ld.text((24,14),'Four replacement houses | reference order 1 / 2 / 3 / 4',font=font,fill='#182e35')
ld.text((24,52),'Actual production meshes | Blender Cycles CPU | native Windows / DX12 unrun',font=small,fill='#344a50')
lineup.paste(Image.open(out/'four-houses-lineup-cpu.png').convert('RGB'),(0,100))
ld.text((24,923),'37 Broad Charcoal Deck     /     1 Raised Entry     /     38 White Loggia     /     43 Lantern Gable',font=small,fill='#344a50')
lineup.save(out/'four-houses-lineup-cpu.jpg',quality=94)
lod = Image.new('RGB',(2200,1420),'#e9edef')
d = ImageDraw.Draw(lod)
d.text((24,16),'Production LOD comparison | compact above / distant silhouette below',font=font,fill='#182e35')
d.text((24,54),'Same metre framing and light | Blender Cycles CPU | no new textures or draw passes',font=small,fill='#344a50')
for col,slot in enumerate(slots):
    for row,view in enumerate(('compact','far')):
        source = Image.open(out/f'house-{slot}-{view}-cpu.png').convert('RGB')
        source.thumbnail((540,610))
        lod.paste(source,(col*550+(550-source.width)//2,100+row*655))
        d.text((col*550+16,710+row*655),f'House {slot} | {view}',font=small,fill='#182e35')
lod.save(out/'four-houses-lod.jpg',quality=93)
evidence = {
    'base_commit':'2e7cea8046b64e3c5fd823bc7afd8a0ccb542361',
    'renderer':'Blender Cycles CPU','native_dx12':False,
    'reference_access':'Original image transfer failed twice. Parent-inspected visual descriptions used; executor did not view originals.',
    'replacements':[{ 'slot':slot,'revision':2,'name':name,'lot':size} for slot,name,size in zip(slots,names,dimensions)],
    'catalog_count':82,'legacy_revision_1':'Exact prior documents retained for saved bindings, excluded from new selection.',
    'night':'Production emissive material flags illustrated with warm emission; DX12 room scheduler, reflections and postprocessing are not reproduced.',
    'limitations':['Dimensions and unseen elevations/plans are authored assumptions.','Game exterior geometry review, not building-code certification.','No functional driveway or vehicle route is introduced.'],
    'meshes':{path.name:hashlib.sha256(path.read_bytes()).hexdigest() for path in sorted(out.glob('house-*.mesh'))},
    'images':{path.name:hashlib.sha256(path.read_bytes()).hexdigest() for path in sorted(out.glob('*-cpu.png'))},
}
(out/'preview-evidence.json').write_text(json.dumps(evidence,indent=2)+'\n')
print(out/'four-houses-review.jpg')
