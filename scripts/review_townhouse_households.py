"""Production household examples plus closeups. Requires exported seeds 42/43/44,
production textures from the lot review, Blender and Pillow. No image synthesis.
"""
import argparse,hashlib,json,shutil,subprocess
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
p=argparse.ArgumentParser();p.add_argument('--exports',type=Path,required=True);p.add_argument('--textures',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--reuse-renders',action='store_true')
a=p.parse_args();root=Path(__file__).resolve().parents[1];out=a.output.resolve();out.mkdir(parents=True,exist_ok=True)
for i,seed in enumerate([42,43,44]):shutil.copyfile(a.exports/str(seed)/'townhouse-roomy.mesh',out/f'townhouse-household-{i}.mesh')
shutil.copytree(a.textures,out/'textures',dirs_exist_ok=True)
if not a.reuse_renders:subprocess.run(['blender','-b','-t','4','--python',str(root/'scripts/render_townhouse_lots.py'),'--',str(out),'--households'],check=True)
fontpath='/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf';font=ImageFont.truetype(fontpath,23);small=ImageFont.truetype(fontpath,19)
overview=Image.open(out/'townhouse-household-0.png').convert('RGB');d=ImageDraw.Draw(overview);d.rectangle((18,overview.height-46,470,overview.height-15),fill='#e2e5e1');d.text((26,overview.height-42),'CPU preview / production mesh / review car',font=small,fill='#394440');overview.save(out/'townhouse-lot-comparison.png')
sheet=Image.new('RGB',(4000,1900),'#e9ece7');d=ImageDraw.Draw(sheet)
d.text((22,17),'Two Tone Townhouse — three coherent households | actual-mesh CPU preview',font=font,fill='#293e3a')
items=[('0','Cycling: bicycle, parcel box, umbrella; empty drying pole'),('1','Gardening: connected hose, watering can, cleaning, laundry'),('2','Restrained: parcel box and one pot'),('0-entry','Entry: open basket, pedals, parcel locker, umbrella stand'),('1-utility','Service wall: vent, covered outlet, tap/reel, drying brackets'),('1-storage','Storage: pot foliage, watering can and clear handling apron'),('1-cleaning','Shed side: clipped broom and open dustpan'),('1-lock','Existing handle plus separate lock plate and keyway')]
for i,(name,label) in enumerate(items):
 x=(i%4)*1000;y=60+(i//4)*900
 im=Image.open(out/f'townhouse-household-{name}.png').convert('RGB');im.thumbnail((1000,840),Image.Resampling.LANCZOS);sheet.paste(im,(x+(1000-im.width)//2,y))
 d.text((x+15,y+848),label,font=small,fill='#293e3a')
d.text((22,1860),'Saved-seed sets; laundry is static. Car is review-only. Same lighting; no native DX12 shader claim.',font=small,fill='#394440')
sheet.save(out/'townhouse-household-details.png')
r={'renderer':'Blender Cycles CPU','samples':32,'native_dx12':False,'seeds':[42,43,44],
   'source_base_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip(),
   'files':{f.name:{'sha256':hashlib.sha256(f.read_bytes()).hexdigest(),'bytes':f.stat().st_size} for f in out.glob('*.png')},
   'meshes':{f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in out.glob('*.mesh')}}
(out/'preview-evidence.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r,indent=2))
