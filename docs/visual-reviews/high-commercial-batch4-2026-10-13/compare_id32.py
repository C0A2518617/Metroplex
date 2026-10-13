"""Same camera/time/palette old published vs successor CPU render, no retouch/resampling."""
from pathlib import Path
import json,hashlib
from PIL import Image,ImageDraw,ImageFont
import numpy as np
p=Path(__file__).resolve().parent;old=p.parent/'high-commercial-batch1-2026-10-13/32';new=p/'32'
oldr={r['file']:r for r in json.loads((old/'renders.json').read_text())};newr={r['file']:r for r in json.loads((new/'renders.json').read_text())}
def metrics(root):return dict(x.split('=',1) for x in (root/'metrics.txt').read_text().splitlines() if '=' in x)
a,b=metrics(old),metrics(new)
for key in ('preview_seed','selected_appearance','binding_scale','near_vertices','near_triangles','width','depth'):assert a[key]==b[key],key
font=ImageFont.truetype('/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc',24);records=[]
for name in ('front-day','near-day','near-night','near-closed'):
 file=name+'.png';aa,bb=oldr[file],newr[file]
 for key in ('hour','state','vertices','visible_triangles','camera','resolution','renderer','samples','denoising','max_bounces','diagnostic_cutaway'):assert aa[key]==bb[key],(file,key)
 output=Image.new('RGB',(2560,776),'#18222b');draw=ImageDraw.Draw(output)
 row=dict(output='id32-before-after-'+file,same_conditions=True,preview_seed=a['preview_seed'],appearance=a['selected_appearance'],source=[])
 for i,(root,record,rev) in enumerate(((old,aa,2),(new,bb,3))):
  src=root/file;h=hashlib.sha256(src.read_bytes()).hexdigest();assert h==record['image_sha256']
  output.paste(Image.open(src),(1280*i,56));draw.text((1280*i+24,14),f'ID32 rev{rev}  /  {name}  /  CPU reference',font=font,fill='white')
  row['source'].append(dict(path=str(src.relative_to(p.parent)),image_sha256=h,mesh_sha256=record['mesh_sha256']))
 output.save(p/row['output']);records.append(row)
(p/'before-after-sources.json').write_text(json.dumps(records,indent=2)+'\n')
roi=(565,70,715,437);audit=dict(image='front-day.png',roi=list(roi),threshold='mean RGB <32, fixed upper facade ROI at native1280x720',note='CPU reference dark-pixel metric only; not an independent defect count or DX12 evidence',source=[])
for root,rev in ((old,2),(new,3)):
 image=root/'front-day.png';arr=np.asarray(Image.open(image).convert('RGB').crop(roi));audit['source'].append(dict(revision=rev,sha256=hashlib.sha256(image.read_bytes()).hexdigest(),dark_pixels=int((arr.mean(axis=2)<32).sum())))
assert audit['source'][1]['dark_pixels']<audit['source'][0]['dark_pixels']
(p/'id32-pixel-audit.json').write_text(json.dumps(audit,indent=2)+'\n')
print('PASS four native before/after pairs, same camera/hour/settings/seed/materials',audit['source'])
