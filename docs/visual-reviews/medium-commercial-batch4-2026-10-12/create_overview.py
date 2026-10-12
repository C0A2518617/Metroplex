"""Unscaled 640x510 crops from identical medium cameras, with source provenance."""
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
import json,hashlib
HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
entries=[(73,'駅前飲食雑居ビル','batch2'),(49,'店舗兼住宅',''),(50,'クリニックモール',''),(11,'塾・事務所','batch2'),(53,'地域スーパー','batch3'),(58,'小型百貨店','batch3'),(12,'駅前商業ビル','batch3'),(41,'ビジネスホテル','batch4'),(68,'家電・家具専門店','batch4'),(75,'娯楽ビル','batch4'),(39,'昭和の商業ビル','batch2')]
font=ImageFont.truetype('/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc',23)
small=ImageFont.truetype('/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc',19)
records=[];camera=None
for state in ('day','night'):
 canvas=Image.new('RGB',(2560,1728),(24,29,35));draw=ImageDraw.Draw(canvas)
 for i,(slot,label,batch) in enumerate(entries):
  folder=HERE.parent/('medium-commercial-'+(batch+'-' if batch else '')+'2026-10-12')/str(slot)
  if state=='night' and slot in (49,50):folder=HERE/str(slot)
  path=folder/('medium-'+state+'.png')
  record=next(r for r in json.loads((folder/'renders.json').read_text()) if r['file']==path.name)
  data=path.read_bytes();assert hashlib.sha256(data).hexdigest()==record['image_sha256']
  cam=record['camera']
  if camera is None:camera=cam
  assert cam==camera,(slot,cam,camera)
  assert record['hour']==(12 if state=='day' else 21)
  original=Image.open(path);assert original.size==(1280,720)
  x=(i%4)*640;y=(i//4)*576
  draw.text((x+16,y+10),f'{slot} / rev2  {label}',font=font,fill='#f2f4f5')
  crop=(320,110,960,620);canvas.paste(original.crop(crop),(x,y+54))
  records.append({'slot':slot,'state':state,'path':str(path.relative_to(ROOT)),'sha256':record['image_sha256'],'camera':cam,'crop':crop,'resampling':False,'mesh_sha256':record['mesh_sha256']})
 x=3*640;y=2*576
 for n,text in enumerate(['中密度商業 11棟 / 全て revision2','昼12時 / 夜21時・同一65mカメラ','原画1280×720から640×510を等倍切抜','Blender Cycles CPU / production mesh','Windows・DX12・GPU性能は未確認','旧revision・保存済み建物を保持']):draw.text((x+24,y+65+n*45),text,font=small,fill='#d9dfe6')
 canvas.save(HERE/('all11-'+state+'.png'))
(HERE/'overview-sources.json').write_text(json.dumps({'same_camera':True,'unscaled_crops':True,'records':records},indent=2,ensure_ascii=False)+'\n')
