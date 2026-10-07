"""Single actual-mesh CPU photo; use textures from review_townhouse_lots.py.
No image synthesis or geometry edits. Requires Blender and Pillow.
"""
import argparse, hashlib, json, shutil, subprocess
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
p=argparse.ArgumentParser()
p.add_argument('--meshes',type=Path,required=True)
p.add_argument('--textures',type=Path,required=True)
p.add_argument('--output',type=Path,required=True)
p.add_argument('--reuse-render',action='store_true')
a=p.parse_args();root=Path(__file__).resolve().parents[1];out=a.output.resolve()
out.mkdir(parents=True,exist_ok=True)
shutil.copyfile(a.meshes/'townhouse-roomy.mesh',out/'townhouse-roomy.mesh')
shutil.copytree(a.textures,out/'textures',dirs_exist_ok=True)
if not a.reuse_render:
    subprocess.run(['blender','-b','-t','4','--python',str(root/'scripts/render_townhouse_lots.py'),
                    '--',str(out),'--single'],check=True)
im=Image.open(out/'townhouse-roomy.png').convert('RGB');d=ImageDraw.Draw(im)
font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf',17)
label='CPU preview  /  production geometry  /  review car'
d.rounded_rectangle((20,im.height-46,478,im.height-17),radius=4,fill='#e2e5e1')
d.text((29,im.height-41),label,font=font,fill='#394440')
photo=out/'townhouse-lot-comparison.png';im.save(photo)
r={'renderer':'Blender Cycles CPU','samples':64,'seed':44,'native_dx12':False,
   'source_base_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip(),
   'image_sha256':hashlib.sha256(photo.read_bytes()).hexdigest(),
   'mesh_sha256':hashlib.sha256((out/'townhouse-roomy.mesh').read_bytes()).hexdigest(),
   'bytes':photo.stat().st_size,'dimensions':list(im.size)}
(out/'preview-evidence.json').write_text(json.dumps(r,indent=2)+'\n')
print(json.dumps(r,indent=2))
