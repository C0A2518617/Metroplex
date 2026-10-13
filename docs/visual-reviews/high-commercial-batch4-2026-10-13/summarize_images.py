"""Equal-scale contact sheets and projected-pixel audit from recorded production cameras."""
import csv,hashlib,json,math
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
ROOT=Path(__file__).resolve().parent
font=ImageFont.truetype('/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc',22)
labels={33:'33 / rev2  市庭マーケット',45:'45 / rev2  駅前小路',32:'32 / rev3  港都ガレリア'}
for time in ['day','night']:
 out=Image.new('RGB',(1680,704),'#18222b');draw=ImageDraw.Draw(out)
 for j,slot in enumerate(labels):
  im=Image.open(ROOT/str(slot)/('medium-'+time+'.png'));assert im.size==(1280,720)
  out.paste(im.crop((360,40,920,680)),(j*560,56));draw.text((j*560+16,12),labels[slot],font=font,fill='white')
 out.save(ROOT/('final3-'+time+'.png'))
# Six published successors at the same medium game-camera scale; no resampling.
old=ROOT.parent/'high-commercial-batch1-2026-10-13'
all_labels={14:'14 / rev2  大央百貨店',32:'32 / rev3  港都ガレリア',60:'60 / rev2  ひかりカメラ・電器',13:'13 / rev2  ホテル蒼都',46:'46 / rev2  みなもファッション館',76:'76 / rev2  星町百貨館・シネマ',69:'69 / rev2  中央百貨店',74:'74 / rev2  光陽 飲食・娯楽館',**labels}
composite_sources=[]
for time in ('day','night'):
 out=Image.new('RGB',(2800,1408),'#18222b');draw=ImageDraw.Draw(out)
 for j,(slot,label) in enumerate(all_labels.items()):
  src=(ROOT if slot in labels else ROOT.parent/'high-commercial-batch2-2026-10-13' if slot in (13,46,76) else ROOT.parent/'high-commercial-batch3-2026-10-13' if slot in (69,74) else old)/str(slot)/('medium-'+time+'.png');im=Image.open(src);assert im.size==(1280,720)
  x,y=(j%5)*560,(j//5)*704
  out.paste(im.crop((360,40,920,680)),(x,y+56));draw.text((x+16,y+12),label,font=font,fill='white')
  composite_sources.append(dict(output='all10-'+time+'.png',slot=slot,input=str(src.relative_to(ROOT.parent)),sha256=hashlib.sha256(src.read_bytes()).hexdigest(),crop=[360,40,920,680],resampled=False))
 out.save(ROOT/('all10-'+time+'.png'))
(ROOT/'composite-sources.json').write_text(json.dumps(composite_sources,indent=2)+'\n')
def dot(a,b):return sum(x*y for x,y in zip(a,b))
def sub(a,b):return [x-y for x,y in zip(a,b)]
def unit(a):return [x/math.sqrt(dot(a,a)) for x in a]
def cross(a,b):return [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]
with (ROOT/'projection.csv').open('w') as f:
 w=csv.writer(f);w.writerow(['slot','camera','world_height_m','focus_distance_m','bounds_width_px','bounds_height_px','0.08m_frame_px_at_focus'])
 for slot in labels:
  path=ROOT/str(slot)
  for c in json.loads((path/'cameras.json').read_text()):
   layer='far' if c['name']=='actual-far' else 'compact' if c['name']=='actual-mid' else 'near'
   with (path/('shop-'+layer+'.mesh')).open() as src:
    n,k=map(int,src.readline().split());points=[list(map(float,src.readline().split()[:3])) for _ in range(n)]
   forward=unit(sub(c['target'],c['eye']));right=unit(cross(forward,[0,1,0]));up=cross(right,forward);focal=360/math.tan(c['vertical_fov']/2)
   projected=[]
   for p in points:
    v=sub(p,c['eye']);z=dot(v,forward)
    if z>c['near_clip']:projected.append([640+dot(v,right)/z*focal,360-dot(v,up)/z*focal])
   extent=[max(p[i] for p in projected)-min(p[i] for p in projected) for i in (0,1)]
   w.writerow([slot,c['name'],c['world_height'],c['distance'],*extent,.08*focal/c['distance']])
files=[]
for p in sorted(ROOT.rglob('*.png')):files.append({'path':str(p.relative_to(ROOT)),'bytes':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest()})
(ROOT/'image-hashes.json').write_text(json.dumps(files,indent=2)+'\n')
print('Images',len(files))
