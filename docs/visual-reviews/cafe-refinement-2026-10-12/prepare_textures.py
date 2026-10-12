from pathlib import Path
import hashlib,json,sys
from PIL import Image
root=Path(sys.argv[1]);out=Path(sys.argv[2]);(out/'textures').mkdir(exist_ok=True,parents=True)
names=[l.split('|')[3] for l in (root/'textures/buildings/textures.manifest').read_text().splitlines() if l.startswith('texture|')]
slots=set()
for mesh in out.glob('cafe-*.mesh'):
 with mesh.open() as f:
  n,_=map(int,f.readline().split())
  for _ in range(n):
   row=f.readline().split();flags,asset=int(row[8]),int(row[11]);slot=((flags>>24)&127)|(128 if asset&(1<<23) and asset&(1<<7) and not asset&(1<<30) else 0)
   if slot:slots.add(slot)
records=[]
for slot in sorted(slots):
 source=root/'textures/buildings'/names[slot-1];data=source.read_bytes()
 if data.startswith(b'version https://git-lfs'):raise RuntimeError('Missing LFS payload: '+str(source))
 Image.open(source).convert('RGBA').resize((512,512),Image.Resampling.BOX).save(out/'textures'/f'{slot}.png')
 records.append({'slice':slot,'file':source.name,'sha256':hashlib.sha256(data).hexdigest()})
(out/'texture-evidence.json').write_text(json.dumps(records,indent=2)+'\n')
